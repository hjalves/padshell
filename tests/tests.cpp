// Host-only unit tests for the non-drawing logic: text buffer,
// pad edge/repeat tracking and the multi-tap input method.
#include <SDL_image.h>
#include <mbedtls/pk.h>
#include <mbedtls/x509_crt.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "../src/apps/fileutil.h"
#include "../src/fall.h"
#include "../src/fsutil.h"
#include "../src/games.h"
#include "../src/gemini/bookmarks.h"
#include "../src/gemini/gempub.h"
#include "../src/gemini/gemtext.h"
#include "../src/gemini/identity.h"
#include "../src/gemini/url.h"
#include "../src/https.h"
#include "../src/image.h"
#include "../src/json.h"
#include "../src/irc/client.h"
#include "../src/irc/message.h"
#include "../src/multitap.h"
#include "../src/netload.h"
#include "../src/highlight.h"
#include "../src/skin.h"
#include "../src/skins/family.h"
#include "../src/pad.h"
#include "../src/qr.h"
#include "../src/radio.h"
#include "../src/ssh/connections.h"
#include "../src/ssh/session.h"
#include "../src/weather.h"
#include "../src/term.h"
#include "../src/textbuffer.h"
#include "../src/tutor.h"
#include "../src/textinput.h"
#include "../src/utf8.h"

static int g_failed = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failed;                                                      \
        }                                                                    \
    } while (0)

static void testBuffer() {
    TextBuffer b;
    b.insert("hello");
    b.newline();
    b.insert("world");
    CHECK(b.text() == "hello\nworld");
    CHECK(b.line() == 1 && b.column() == 5);

    b.home();
    b.backspace();  // joins lines
    CHECK(b.text() == "helloworld");
    CHECK(b.line() == 0 && b.column() == 5);

    b.deleteForward();
    CHECK(b.text() == "helloorld");

    b.setText("ab\ncdef\ng");
    b.end();
    b.down();
    CHECK(b.line() == 1 && b.column() == 2);
    b.down();  // short line clamps...
    CHECK(b.line() == 2 && b.column() == 1);
    b.up();    // ...but remembers the goal column
    CHECK(b.line() == 1 && b.column() == 2);
    CHECK(!b.modified());

    // UTF-8: cursor steps over whole codepoints.
    b.setText("h\xC3\xA9llo");  // "héllo"
    b.right();
    b.right();
    CHECK(b.column() == 2 && b.col() == 3);
    b.backspace();
    CHECK(b.text() == "hllo");

    b.setText("x");
    b.insert("1\n2\n3");
    CHECK(b.text() == "1\n2\n3x");

    // Round-trip through disk.
    std::string path = "/tmp/padshell_test.txt";
    b.setText("line one\nline two");
    CHECK(b.save(path));
    TextBuffer c;
    CHECK(c.load(path));
    CHECK(c.text() == "line one\nline two");
    std::remove(path.c_str());
}

static void testTracker() {
    PadTracker t;
    Gamepad s = t.update(South, 0, 0, 0, 0, 0);
    CHECK(s.hit(South) && s.rep(South));
    s = t.update(South, 0, 0, 0, 0, 100);
    CHECK(!s.hit(South) && !s.rep(South));
    s = t.update(South, 0, 0, 0, 0, 400);  // past repeat delay
    CHECK(s.rep(South) && !s.hit(South));
    s = t.update(South, 0, 0, 0, 0, 410);  // within repeat rate
    CHECK(!s.rep(South));
    s = t.update(0, 0, 0, 0, 0, 500);
    CHECK(s.released & South);
}

// Drives a MultiTap with a simulated clock. Each call is one frame.
struct Sim {
    MultiTap tap;
    PadTracker tracker;
    uint32_t now = 0;
    uint32_t held = 0;
    std::string out;  // committed text, with \n and markers like <BS> and <UN>

    void frame(uint32_t dt = 16) {
        now += dt;
        std::vector<TextEvent> ev;
        tap.update(tracker.update(held, 0, 0, 0, 0, now), ev);
        for (auto& e : ev) {
            switch (e.kind) {
                case TextEvent::Insert: out += e.text; break;
                case TextEvent::Newline: out += "\n"; break;
                case TextEvent::Backspace: out += "<BS>"; break;
                case TextEvent::Undo: out += "<UN>"; break;
                case TextEvent::Redo: out += "<RE>"; break;
                case TextEvent::Left: out += "<L>"; break;
                case TextEvent::Right: out += "<R>"; break;
                case TextEvent::Up: out += "<U>"; break;
                case TextEvent::Down: out += "<D>"; break;
            }
        }
    }
    void press(uint32_t b, int times = 1) {
        for (int i = 0; i < times; ++i) {
            held |= b; frame();
            held &= ~b; frame();
        }
    }
    void hold(uint32_t b) { held |= b; frame(); }
    void release(uint32_t b) { held &= ~b; frame(); }
    void wait(uint32_t ms) { frame(ms); }
};

static void testMultiTap() {
    {   // Spec example: A twice, wait, X once, wait -> "bd" (A = South, X = West).
        Sim s;
        s.press(South, 2);
        CHECK(s.tap.pendingText() == "b" && s.out.empty());
        s.wait(1000);
        CHECK(s.out == "b" && !s.tap.hasPending());
        s.press(West);
        s.wait(1000);
        CHECK(s.out == "bd");
    }
    {   // A different group commits immediately; same group cycles and wraps.
        Sim s;
        s.press(South);
        s.press(DRight, 5);  // w x y z w
        CHECK(s.out == "a" && s.tap.pendingText() == "w");
        s.press(DDown);
        CHECK(s.out == "aw" && s.tap.pendingText() == "m");
    }
    {   // Not committed before the full second of inactivity.
        Sim s;
        s.press(South);
        s.wait(900);
        CHECK(s.out.empty());
        s.press(South);  // cycling restarts the timer
        s.wait(900);
        CHECK(s.out.empty() && s.tap.pendingText() == "b");
        s.wait(200);
        CHECK(s.out == "b");
    }
    {   // Symbols (hold left trigger).
        Sim s;
        s.hold(ZL);
        CHECK(s.tap.mode() == MultiTap::Mode::Symbols);
        s.press(DLeft, 3);  // ' " (
        CHECK(s.tap.pendingText() == "(");
        s.press(DRight);    // another group: commit (, start )
        CHECK(s.out == "(" && s.tap.pendingText() == ")");
        s.press(East, 2);   // 0 #
        CHECK(s.out == "()" && s.tap.pendingText() == "#");
        s.press(DUp, 7);    // - / _ @ & ~ backslash
        CHECK(s.tap.pendingText() == "\\");
        s.press(DUp);       // wraps around to -
        CHECK(s.tap.pendingText() == "-");
        s.release(ZL);      // releasing the trigger commits
        CHECK(s.out == "()#-");
        s.press(South);     // back to letters
        CHECK(s.tap.pendingText() == "a");
    }
    {   // ZL reaches every digit and printable ASCII symbol exactly once, in at
        // most seven presses.
        int seen[128] = {};
        for (const auto& g : MultiTap::symbols()) {
            CHECK(std::strlen(g.chars) <= 7);
            for (const char* c = g.chars; *c; ++c) seen[(unsigned char)*c]++;
        }
        for (int c = 33; c < 127; ++c)
            if (!std::isalpha(c)) CHECK(seen[c] == 1);
    }
    {   // Uppercase is one-shot and applies to the character being previewed.
        Sim s;
        s.press(South);
        s.press(L);
        CHECK(s.tap.pendingText() == "A");
        s.wait(1000);
        s.press(South);
        s.wait(1000);
        CHECK(s.out == "Aa" && !s.tap.uppercase());
    }
    {   // Toggling uppercase restarts the pending character's timer.
        Sim s;
        s.press(South);
        s.wait(900);
        s.press(L);
        s.wait(900);
        CHECK(s.out.empty());
        s.wait(200);
        CHECK(s.out == "A");
    }
    {   // Holding the shoulder through commits keeps uppercase on; after release
        // it stays on until the next commit.
        Sim s;
        s.hold(L);                  // toggles on
        s.press(South); s.wait(1000);
        s.press(West); s.wait(1000);
        CHECK(s.out == "AD" && s.tap.uppercase());
        s.release(L);
        CHECK(s.tap.uppercase());
        s.press(North); s.wait(1000);
        CHECK(s.out == "ADG" && !s.tap.uppercase());
        s.press(North); s.wait(1000);
        CHECK(s.out == "ADGg");
    }
    {   // Right trigger: commands; pressing it commits the pending character.
        Sim s;
        s.press(South);
        s.hold(ZR);
        CHECK(s.out == "a" && s.tap.mode() == MultiTap::Mode::Commands);
        s.press(confirmBtn());  // newline
        s.press(backBtn());     // backspace
        s.press(West);      // undo
        s.press(North);     // redo
        s.press(DUp);       // D-pad moves the cursor while ZR is held
        CHECK(s.out == "a\n<BS><UN><RE><U>");
        // Holding backspace repeats after the delay, like space on R.
        Sim h;
        h.hold(ZR);
        h.held |= backBtn(); h.frame();  // one backspace on the press
        CHECK(h.out == "<BS>");
        for (int i = 0; i < 20; ++i) h.frame();  // 320 ms: before the 350 ms delay
        CHECK(h.out == "<BS>");
        for (int i = 0; i < 20; ++i) h.frame();  // to 640 ms: repeating every 45 ms
        size_t n = 0;
        for (size_t at = 0; (at = h.out.find("<BS>", at)) != std::string::npos; at += 4) ++n;
        CHECK(n >= 5);
        s.hold(ZL);         // both triggers: commands win
        s.press(confirmBtn());
        CHECK(s.out == "a\n<BS><UN><RE><U>\n");
    }
    {   // R: space in one press; it commits the pending character first, so
        // the same group can be typed twice in a row without waiting.
        Sim s;
        s.press(South, 2);
        s.press(R);
        CHECK(s.out == "b " && !s.tap.hasPending());
        s.press(South);
        s.press(R);
        s.press(South);
        CHECK(s.out == "b a " && s.tap.pendingText() == "a");
        s.hold(ZL);      // also with a trigger held
        s.press(R);
        CHECK(s.out == "b a a ");
    }
}

static void testUndo() {
    TextBuffer b;
    CHECK(!b.undo() && !b.redo());  // nothing yet
    // Typing goes back a word at a time, the word with its spaces.
    for (const char* c : {"o", "n", "e", " ", "t", "w", "o", " ", " ", "x"}) b.insert(c);
    CHECK(b.text() == "one two  x");
    CHECK(b.undo() && b.text() == "one two  ");
    CHECK(b.undo() && b.text() == "one ");
    CHECK(b.undo() && b.text().empty());
    CHECK(!b.undo());
    // Redo walks forward again, cursor included; a new edit drops the rest.
    CHECK(b.redo() && b.text() == "one " && b.col() == 4);
    CHECK(b.redo() && b.text() == "one two  ");
    b.insert("y");
    CHECK(!b.redo() && b.text() == "one two  y");

    // A run of backspaces is one step; each newline is its own.
    b.setText("hello");
    CHECK(!b.undo());  // setText starts a fresh history
    b.moveToEnd();
    for (int i = 0; i < 3; ++i) b.backspace();
    CHECK(b.text() == "he");
    b.newline();
    b.insert("x");
    CHECK(b.text() == "he\nx");
    CHECK(b.undo() && b.text() == "he\n");
    CHECK(b.undo() && b.text() == "he" && b.line() == 0 && b.col() == 2);
    CHECK(b.undo() && b.text() == "hello" && b.col() == 5);
    CHECK(!b.undo());

    // Moving the cursor ends a step, even mid-word.
    b.setText("");
    b.insert("a");
    b.insert("b");
    b.left();
    b.insert("c");
    CHECK(b.text() == "acb");
    CHECK(b.undo() && b.text() == "ab");
    CHECK(b.undo() && b.text().empty());

    // Nothing to delete is no step; UTF-8 survives the round trip.
    b.setText("");
    b.backspace();
    CHECK(!b.undo());
    b.insert("caf\xC3\xA9");
    b.backspace();
    CHECK(b.text() == "caf" && b.undo() && b.text() == "caf\xC3\xA9");
    CHECK(b.modified());
}

static void testTextInput() {
    // ZR + backspace edits a non-empty field and cancels an empty one;
    // ZR + newline submits.
    TextInput in;
    PadTracker tr;
    uint32_t now = 0;
    auto frame = [&](uint32_t held) { return in.update(tr.update(held, 0, 0, 0, 0, now += 16)); };
    auto chord = [&](Btn b) {
        frame(ZR);
        TextInput::Result r = frame(ZR | b);
        frame(ZR);
        frame(0);
        return r;
    };
    in.set("ab");
    CHECK(chord(backBtn()) == TextInput::Result::None && in.text() == "a");
    CHECK(chord(backBtn()) == TextInput::Result::None && in.text() == "");
    CHECK(chord(backBtn()) == TextInput::Result::Cancel);

    // Holding ZR + backspace repeats and clears the field, but doesn't
    // cancel it once empty; a fresh press then does.
    in.set("abcdef");
    frame(ZR);
    TextInput::Result held = TextInput::Result::None;
    for (int i = 0; i < 80; ++i)  // ~1.3 s held
        if (frame(ZR | backBtn()) != TextInput::Result::None) held = TextInput::Result::Cancel;
    CHECK(in.text().empty() && held == TextInput::Result::None);
    frame(ZR);
    frame(0);
    CHECK(chord(backBtn()) == TextInput::Result::Cancel);
    in.set("go");
    CHECK(chord(confirmBtn()) == TextInput::Result::Submit && in.text() == "go");

    // Multi-line (Gemini status 10): newline inserts a line break instead,
    // the D-pad moves between lines, and undo and redo work in the field.
    in.set("ab", true);
    CHECK(chord(confirmBtn()) == TextInput::Result::None && in.text() == "ab\n");
    frame(South);
    frame(0);
    in.flush();
    CHECK(in.text() == "ab\na");
    CHECK(chord(West) == TextInput::Result::None && in.text() == "ab\n");   // undo the a
    CHECK(chord(West) == TextInput::Result::None && in.text() == "ab");     // and the newline
    CHECK(chord(West) == TextInput::Result::None && in.text() == "ab");     // set() text stays
    CHECK(chord(North) == TextInput::Result::None && in.text() == "ab\n");  // redo
}

// Encodes a w x h surface (left half red, right half blue) as PNG or JPEG.
static std::string encodeTestImage(int w, int h, bool jpeg) {
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    SDL_Rect left{0, 0, w / 2, h}, right{w / 2, 0, w - w / 2, h};
    SDL_FillRect(s, &left, SDL_MapRGB(s->format, 255, 0, 0));
    SDL_FillRect(s, &right, SDL_MapRGB(s->format, 0, 0, 255));
    std::string buf(1 << 20, '\0');
    SDL_RWops* rw = SDL_RWFromMem(buf.data(), (int)buf.size());
    if (jpeg) IMG_SaveJPG_RW(s, rw, 0, 90);
    else IMG_SavePNG_RW(s, rw, 0);
    buf.resize((size_t)SDL_RWtell(rw));
    SDL_RWclose(rw);
    SDL_FreeSurface(s);
    return buf;
}

static void testImages() {
    using namespace std::string_literals;
    int w, h;
    // Headers of each format.
    std::string png = "\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\0\x01\x2c\0\0\0\xc8"s;
    CHECK(img::sniff(png, w, h) == std::string("png") && w == 300 && h == 200);
    CHECK(img::sniff("GIF89a\x40\x01\xf0\x00"s, w, h) == std::string("gif") && w == 320 && h == 240);
    std::string bmp = "BM"s + std::string(12, '\0') + "\x28\0\0\0\x10\0\0\0\xf8\xff\xff\xff"s;  // height -8: top-down
    CHECK(img::sniff(bmp, w, h) == std::string("bmp") && w == 16 && h == 8);
    std::string vp8x = "RIFF\0\0\0\0WEBPVP8X"s + std::string(8, '\0') + "\x7f\x02\0\xdf\x01\0"s;
    CHECK(img::sniff(vp8x, w, h) == std::string("webp") && w == 640 && h == 480);
    std::string vp8l = "RIFF\0\0\0\0WEBPVP8L\0\0\0\0\x2f"s + "\x3f\x00\x0f\x00"s + std::string(5, '\0');
    CHECK(img::sniff(vp8l, w, h) == std::string("webp") && w == 64 && h == 61);
    CHECK(img::sniff("not an image", w, h) == nullptr);
    CHECK(img::sniff("\x89PNG\r\n"s, w, h) == nullptr);  // truncated

    // Huge dimensions are refused before decoding.
    std::string huge = "\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR\0\x01\0\0\0\x01\0\0"s;  // 65536 x 65536
    std::string error;
    CHECK(!img::decode(huge, 1280, 720, error) && error.find("too large") != std::string::npos);
    CHECK(!img::decode("garbage", 1280, 720, error) && error.find("format") != std::string::npos);

    // Real files: sniffed size, then decoded and shrunk to fit (aspect kept).
    for (bool jpeg : {false, true}) {
        const std::string data = encodeTestImage(1000, 400, jpeg);
        CHECK(img::sniff(data, w, h) == std::string(jpeg ? "jpeg" : "png") && w == 1000 && h == 400);
        auto im = img::decode(data, 300, 300, error);
        CHECK(im && im->srcW == 1000 && im->srcH == 400 && im->surface->w == 300 && im->surface->h == 120);
        if (!im) continue;
        auto px = [&](int x, int y) { return ((const uint32_t*)im->surface->pixels)[y * im->surface->pitch / 4 + x]; };
        CHECK(((px(10, 60) >> 16) & 0xFF) > 200 && (px(10, 60) & 0xFF) < 50);    // red on the left
        CHECK(((px(290, 60) >> 16) & 0xFF) < 50 && (px(290, 60) & 0xFF) > 200);  // blue on the right
        auto small = img::decode(data, 2000, 2000, error);  // never enlarged
        CHECK(small && small->surface->w == 1000 && small->surface->h == 400);
    }
}

static void testIdentities() {
    using gem::Identities;
    using gem::Url;
    CHECK(Identities::cleanName("  Alice B. / 2 ") == "Alice-B-2");
    CHECK(Identities::cleanName("../../etc") == "etc");
    CHECK(Identities::cleanName("!!!").empty());
    CHECK(Identities::scopeOf(Url::parse("gemini://Host.example/app/login?x")) == "gemini://host.example:1965/app/");
    CHECK(Identities::scopeOf(Url::parse("gemini://host.example")) == "gemini://host.example:1965/");

    char tmpl[] = "/tmp/padshell-ids-XXXXXX";
    const std::string dir = std::string(mkdtemp(tmpl)) + "/identities/";
    {
        Identities ids(dir);
        CHECK(ids.names().empty());
        std::string name = "alice", error;
        CHECK(ids.create(name, error) && name == "alice");
        CHECK(!ids.create(name, error) && error.find("already") != std::string::npos);
        std::string blank = "  ";
        CHECK(!ids.create(blank, error));
        CHECK(ids.names() == std::vector<std::string>{"alice"});
        CHECK(ids.fingerprint("alice").size() == 64);

        // Scopes: the longest prefix wins; other hosts, ports and sibling
        // directories never get the identity.
        ids.use("gemini://host.example:1965/app/", "alice");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/")) == "alice");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/x/y?q")) == "alice");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/apple")).empty());
        CHECK(ids.forUrl(Url::parse("gemini://host.example/")).empty());
        CHECK(ids.forUrl(Url::parse("gemini://host.example:1966/app/")).empty());
        CHECK(ids.forUrl(Url::parse("gemini://host.example.evil/app/")).empty());
        CHECK(ids.matchingScope(Url::parse("gemini://host.example/app/x")) == "gemini://host.example:1965/app/");
        ids.use("gemini://host.example:1965/app/private/", "bob");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/private/x")) == "bob");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/x")) == "alice");
    }
    {   // Scopes are saved; "" stops using an identity there.
        Identities ids(dir);
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/x")) == "alice");
        ids.use("gemini://host.example:1965/app/", "");
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/x")).empty());
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/private/x")) == "bob");
    }
    {   // The files are a self-signed certificate (CN = name) and its key.
        Identities ids(dir);
        gem::ClientCert c;
        CHECK(ids.load("alice", c));
        mbedtls_x509_crt crt;
        mbedtls_pk_context key;
        mbedtls_x509_crt_init(&crt);
        mbedtls_pk_init(&key);
        CHECK(mbedtls_x509_crt_parse(&crt, (const unsigned char*)c.certPem.c_str(), c.certPem.size() + 1) == 0);
        CHECK(mbedtls_pk_parse_key(&key, (const unsigned char*)c.keyPem.c_str(), c.keyPem.size() + 1, nullptr, 0) == 0);
        CHECK(mbedtls_pk_check_pair(&crt.pk, &key) == 0);
        char subject[128];
        mbedtls_x509_dn_gets(subject, sizeof subject, &crt.subject);
        CHECK(std::string(subject) == "CN=alice");
        CHECK(crt.valid_to.year >= crt.valid_from.year + 99);
        // Renaming keeps the certificate (and so the fingerprint sites know).
        const std::string fp = ids.fingerprint("alice");
        ids.use("gemini://a.example:1965/", "alice");
        ids.use("gemini://b.example:1965/x/", "alice");
        std::string bob = "bob", to = "bob", error;
        CHECK(ids.create(bob, error));
        CHECK(!ids.rename("alice", to, error) && error.find("already") != std::string::npos);
        to = "Alice Two";
        CHECK(ids.rename("alice", to, error) && to == "Alice-Two");
        CHECK(ids.names() == (std::vector<std::string>{"Alice-Two", "bob"}));
        CHECK(ids.fingerprint("Alice-Two") == fp);
        CHECK(ids.forUrl(Url::parse("gemini://a.example/")) == "Alice-Two");
        CHECK(ids.forUrl(Url::parse("gemini://b.example/x/y")) == "Alice-Two");
        CHECK(Identities(dir).forUrl(Url::parse("gemini://a.example/")) == "Alice-Two");  // saved
        // Deleting removes the files and every scope that used it.
        CHECK(ids.remove("Alice-Two", error));
        CHECK(ids.names() == std::vector<std::string>{"bob"});
        CHECK(ids.forUrl(Url::parse("gemini://a.example/")).empty());
        CHECK(ids.forUrl(Url::parse("gemini://host.example/app/private/x")) == "bob");  // bob's scope stays
        CHECK(!ids.remove("Alice-Two", error));
        uint32_t flags = 0;
        CHECK(mbedtls_x509_crt_verify(&crt, &crt, nullptr, nullptr, &flags, nullptr, nullptr) == 0);  // self-signed
        mbedtls_pk_free(&key);
        mbedtls_x509_crt_free(&crt);
    }
}

static void testAnsi() {
    using gem::AnsiStyle;
    AnsiStyle st;
    // Plain text: untouched, no spans.
    std::string t = "plain";
    CHECK(gem::stripAnsi(t, st).empty() && t == "plain");
    // Basic colours, bold, reset; spans are byte offsets into the stripped text.
    t = "a\x1b[31mred\x1b[1;32mgreen\x1b[0m end";
    auto sp = gem::stripAnsi(t, st);
    CHECK(t == "aredgreen end");
    CHECK(sp.size() == 4 && sp[0].start == 0 && sp[0].style.plain());
    CHECK(sp[1].start == 1 && sp[1].style.fg == 1 && !sp[1].style.bold);
    CHECK(sp[2].start == 4 && sp[2].style.fg == 2 && sp[2].style.bold);
    CHECK(sp[3].start == 9 && sp[3].style.plain() && st.plain());
    // 256 colours, RGB, bright, backgrounds, reverse, "\x1b[m" reset.
    t = "\x1b[38;5;208mx\x1b[48;2;1;2;3my\x1b[95;7mz\x1b[m";
    sp = gem::stripAnsi(t, st);
    CHECK(t == "xyz" && sp.size() == 3);
    CHECK(sp[0].style.fg == 208);
    CHECK(sp[1].style.bg == (AnsiStyle::kRgb | 0x010203) && sp[1].style.fg == 208);
    CHECK(sp[2].style.fg == 13 && sp[2].style.reverse);
    CHECK(st.plain());
    // Other sequences are removed: cursor moves, erase, OSC titles, charset.
    t = "\x1b[2J\x1b[1;1Hhi\x1b]0;title\x07!\x1b(B\x1b]8;;http://x\x1b\\ok";
    CHECK(gem::stripAnsi(t, st).empty() && t == "hi!ok");
    t = "cut\x1b";  // lone ESC at the end
    CHECK(gem::stripAnsi(t, st).empty() && t == "cut");
    t = "\x1b[38;5m?";  // malformed: ignored, no crash
    gem::stripAnsi(t, st);
    CHECK(t == "?");
    st = AnsiStyle{};
    // Colour carries over to the next line (terminal semantics in pre blocks).
    t = "\x1b[34mblue";
    gem::stripAnsi(t, st);
    t = "still";
    sp = gem::stripAnsi(t, st);
    CHECK(sp.size() == 1 && sp[0].start == 0 && sp[0].style.fg == 4);

    // In gemtext: pre blocks carry colour across lines and reset at the
    // fence; other lines start plain; link labels are stripped.
    auto lines = gem::parseGemtext("```\n\x1b[31mone\ntwo\x1b[0m\n```\nthree\n=> /x \x1b[1mlabel\x1b[0m\n=> /y \x1b[0m\n");
    CHECK(lines.size() == 5);
    CHECK(lines[0].text == "one" && lines[0].spans.size() == 1 && lines[0].spans[0].style.fg == 1);
    CHECK(lines[1].text == "two" && lines[1].spans.size() == 1 && lines[1].spans[0].style.fg == 1);
    CHECK(lines[2].text == "three" && lines[2].spans.empty());
    CHECK(lines[3].text == "label");
    CHECK(lines[4].text == "/y");  // label was only escape codes
    // Palette: basic, cube and grey ramp.
    CHECK(gem::ansiRgb(16) == 0x000000 && gem::ansiRgb(231) == 0xFFFFFF && gem::ansiRgb(196) == 0xFF0000);
    CHECK(gem::ansiRgb(232) == 0x080808 && gem::ansiRgb(AnsiStyle::kRgb | 0x123456) == 0x123456);
}

static void testDeleteLastLine() {
    TextBuffer b;
    b.setText("first\nsecond");
    b.deleteLastLine();
    CHECK(b.text() == "first");
    b.setText("first\n");
    b.deleteLastLine();
    CHECK(b.text() == "first");
    b.deleteLastLine();
    CHECK(b.text().empty());
    b.setText("a\n\n");
    b.deleteLastLine();
    CHECK(b.text() == "a\n");
    b.setText("");
    b.deleteLastLine();
    CHECK(b.text().empty() && !b.modified());
}

static void testReplaceFile() {
    char tmpl[] = "/tmp/padshell-replace-XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    auto write = [](const std::string& path, const char* text) {
        FILE* f = std::fopen(path.c_str(), "w");
        std::fputs(text, f);
        std::fclose(f);
    };
    auto read = [](const std::string& path) {
        std::string out;
        if (FILE* f = std::fopen(path.c_str(), "r")) {
            char buf[64];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
            std::fclose(f);
        }
        return out;
    };
    auto exists = [](const std::string& path) {
        struct stat st;
        return stat(path.c_str(), &st) == 0;
    };
    // A plain rename, where it replaces (here).
    const std::string path = dir + "/notes.txt", tmp = path + ".tmp";
    write(path, "old");
    write(tmp, "new");
    CHECK(replaceFile(tmp, path) && read(path) == "new" && !exists(tmp) && !exists(path + ".old"));
    // Where a plain rename is refused (as on the Switch; here, onto an empty
    // directory): the old one is moved aside, then dropped.
    const std::string d = dir + "/was-a-dir";
    mkdir(d.c_str(), 0755);
    write(d + ".tmp", "file");
    CHECK(replaceFile(d + ".tmp", d) && read(d) == "file" && !exists(d + ".old") && !exists(d + ".tmp"));
    // Can't be done: the target is left alone, the new file kept.
    write(tmp, "newer");
    CHECK(!replaceFile(tmp, dir + "/missing/notes.txt") && read(tmp) == "newer" && read(path) == "new");
    std::remove(tmp.c_str());
    std::remove(path.c_str());
    std::remove(d.c_str());
    rmdir(dir.c_str());
}

static void testFileHelpers() {
    CHECK(files::parent("/home/me/docs") == "/home/me");
    CHECK(files::parent("/home/") == "/");
    CHECK(files::parent("/home") == "/");
    CHECK(files::parent("/") == "/");
    CHECK(files::join("/", "etc") == "/etc");
    CHECK(files::join("/home/me", "a b") == "/home/me/a b");
    CHECK(files::baseName("/home/me/notes.txt") == "notes.txt");
    CHECK(files::baseName("/home/me/") == "me");
    CHECK(files::isText("") && files::isText("plain\r\n") && files::isText("caf\xC3\xA9 \xF0\x9F\x98\x80"));
    CHECK(!files::isText(std::string("a\0b", 3)));
    CHECK(!files::isText("\xC3"));          // cut short
    CHECK(!files::isText("\xC0\xAF"));      // overlong
    CHECK(!files::isText("\x89PNG\r\n"));   // binary
    CHECK(files::isImageName("Photo.JPG") && files::isImageName("a.webp") && !files::isImageName("png"));
    CHECK(files::formatSize(0) == "0 B" && files::formatSize(1023) == "1023 B");
    CHECK(files::formatSize(1536) == "1.5 KB" && files::formatSize(23u << 20) == "23 MB");
    CHECK(files::validName("a.txt") && !files::validName("") && !files::validName("..") && !files::validName("a/b"));

    std::vector<ssh::Entry> e;
    for (const char* n : {"f10.txt", "B", "f2.txt", "a", "f02.txt", "F1.txt"}) e.push_back({n, false, false, 0, 0, 0});
    e.push_back({"zdir", true, false, 0, 0, 0});
    e.push_back({"Adir", true, false, 0, 0, 0});
    files::sortEntries(e);
    std::string order;
    for (const ssh::Entry& x : e) order += x.name + " ";
    CHECK(order == "Adir zdir a B F1.txt f02.txt f2.txt f10.txt ");
}

static void testLocalFiles() {
    using ssh::FileOp;
    char tmpl[] = "/tmp/padshell-files-XXXXXX";
    const std::string dir = mkdtemp(tmpl);
    auto run = [&](FileOp op, const std::string& path, const std::string& to = "", const std::string& data = "") {
        return files::local({op, path, to, data, 7}, dir);
    };
    ssh::FileReply r = run(FileOp::Home, "");
    CHECK(r.ok && r.path == dir && r.id == 7);
    CHECK(run(FileOp::Write, dir + "/a.txt", "", "one\r\ntwo\n").ok);
    r = run(FileOp::Read, dir + "/a.txt");
    CHECK(r.ok && r.data == "one\r\ntwo\n");
    CHECK(run(FileOp::Write, dir + "/a.txt", "", "new").ok);  // over the old one
    CHECK(run(FileOp::Read, dir + "/a.txt").data == "new");
    CHECK(run(FileOp::Mkdir, dir + "/sub").ok);
    CHECK(!run(FileOp::Mkdir, dir + "/sub").ok);
    CHECK(run(FileOp::Write, dir + "/sub/b", "", "").ok);
    r = run(FileOp::List, dir);
    CHECK(r.ok && r.entries.size() == 2);
    for (const ssh::Entry& e : r.entries) CHECK(e.name == "sub" ? e.dir : (!e.dir && e.size == 3));
    r = run(FileOp::Rename, dir + "/a.txt", dir + "/sub");
    CHECK(!r.ok && r.error == "That name is already taken.");
    CHECK(run(FileOp::Rename, dir + "/a.txt", dir + "/c.txt").ok);
    // A folder goes with everything in it; a link in it goes, not what it points to.
    CHECK(run(FileOp::Mkdir, dir + "/sub/deeper").ok && run(FileOp::Write, dir + "/sub/deeper/d", "", "x").ok);
    CHECK(run(FileOp::Mkdir, dir + "/kept").ok && run(FileOp::Write, dir + "/kept/k", "", "k").ok);
    CHECK(symlink((dir + "/kept").c_str(), (dir + "/sub/link").c_str()) == 0);
    CHECK(run(FileOp::Rmdir, dir + "/sub").ok);
    CHECK(!run(FileOp::List, dir + "/sub").ok && run(FileOp::Read, dir + "/kept/k").data == "k");
    CHECK(run(FileOp::Remove, dir + "/kept/k").ok && run(FileOp::Rmdir, dir + "/kept").ok);
    CHECK(run(FileOp::Remove, dir + "/c.txt").ok);
    r = run(FileOp::Read, dir + "/c.txt");
    CHECK(!r.ok && r.error == "There's no such file or folder.");
    CHECK(run(FileOp::List, dir).entries.empty());
    rmdir(dir.c_str());
}

static double luminance(Color c) {
    auto ch = [](uint8_t v) {
        const double x = v / 255.0;
        return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * ch(c.r) + 0.7152 * ch(c.g) + 0.0722 * ch(c.b);
}

static double contrast(Color a, Color b) {
    const double x = luminance(a), y = luminance(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

static void testTermColors() {
    // Every tuned colour (but black on dark themes, white on light ones,
    // which are for backgrounds) reads at 4.5:1 on every theme's background.
    const fam::Palette* all[] = {&fam::themes::midnight, &fam::themes::ocean, &fam::themes::carbon, &fam::themes::neon,
                                 &fam::themes::ember,    &fam::themes::day,   &fam::themes::cyber,  &fam::themes::vapor,
                                 &fam::themes::sunset,   &fam::themes::ice,   &fam::themes::dusk,   &fam::themes::lava,
                                 &fam::themes::gold,     &fam::themes::tropic, &fam::themes::rose,  &fam::themes::moon,
                                 &fam::themes::night,    &fam::themes::space, &fam::themes::ruby,   &fam::themes::emerald};
    for (const fam::Palette* p : all) {
        const term::Colors set = p->light ? term::Colors::TunedLight : term::Colors::TunedDark;
        for (int i = p->light ? 0 : 1; i < (p->light ? 15 : 16); ++i) {
            const double cr = contrast(term::ansiColor(set, i), p->bg);
            if (cr < 4.5) std::printf("  colour %d is %.2f:1 on a %s background\n", i, cr, p->light ? "light" : "dark");
            CHECK(cr >= 4.5);
        }
    }
    // The standard blue is the one that was too dark.
    CHECK(contrast(term::ansiColor(term::Colors::Standard, 4), fam::themes::neon.bg) < 3);

    // The terminal's cells take the colours, the ones already on screen too.
    term::Terminal t(4, 20);
    t.feed("\x1b[34mb\x1b[1;34mB\x1b[0m");
    auto same = [](Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; };
    CHECK(same(t.cell(0, 0).fg, term::ansiColor(term::Colors::Standard, 4)));
    CHECK(same(t.cell(0, 1).fg, term::ansiColor(term::Colors::Standard, 4)));  // bold isn't bright
    t.setColors(term::Colors::TunedDark);
    CHECK(same(t.cell(0, 0).fg, term::ansiColor(term::Colors::TunedDark, 4)));
    // Bold turns bright as text arrives (libvterm keeps the brightened index).
    t.feed("\x1b[1;34mB\x1b[0m");
    CHECK(same(t.cell(0, 2).fg, term::ansiColor(term::Colors::TunedDark, 12)));
    t.setColors(term::Colors::Standard);
    CHECK(same(t.cell(0, 0).fg, term::ansiColor(term::Colors::Standard, 4)));
    // A colour asked for by RGB stays as asked.
    t.feed("\x1b[38;2;1;2;3mx");
    t.setColors(term::Colors::TunedLight);
    CHECK(same(t.cell(0, 3).fg, Color{1, 2, 3, 255}));
}

// The role (or kDefault) and boldness at byte `at` of a highlighted line.
static std::pair<uint32_t, bool> mdAt(const gem::Line& l, size_t at) {
    gem::AnsiStyle st;
    for (const gem::AnsiSpan& s : l.spans)
        if (s.start <= at) st = s.style;
    if (st.fg == gem::AnsiStyle::kDefault) return {st.fg, st.bold};
    return {st.fg & ~gem::AnsiStyle::kLook, st.bold};
}

static void testMarkdown() {
    using A = gem::AnsiStyle;
    const uint32_t none = A::kDefault;
    using L = hl::Lang;
    CHECK(hl::langFor("README.md") == L::Markdown && hl::langFor("/a.b/x.MarkDown") == L::Markdown &&
          hl::langFor("md") == L::None && hl::langFor("notes.txt") == L::None && hl::langFor("/x.md/notes") == L::None);
    CHECK(hl::langFor("index.gmi") == L::Gemtext && hl::langFor("system_settings.ini") == L::Config &&
          hl::langFor("Cargo.toml") == L::Config && hl::langFor(".gitconfig") == L::Config &&
          hl::langFor("boot.LOG") == L::Log && hl::langFor("fix.patch") == L::Diff);
    const auto lines = hl::highlight(L::Markdown,
        "---\ntitle: x\n---\n# Title\n## Sub\n#### Deep\nplain `code` and **bold** and *em* and [a link](http://x)\n"
        "- item\n12. step\n- [x] done\n> quoted\n```sh\n# not a heading\n```\n***\nsnake_case_name stays\r\n");
    CHECK(lines.size() == 16);
    CHECK(lines[0].text == "---" && mdAt(lines[1], 0).first == A::Muted && mdAt(lines[2], 0).first == A::Muted);
    CHECK(mdAt(lines[3], 0) == std::make_pair(uint32_t(A::H1), true));
    CHECK(mdAt(lines[3], 3).first == A::H1);
    CHECK(mdAt(lines[4], 0).first == A::H2);
    CHECK(mdAt(lines[5], 0).first == A::H3);
    const gem::Line& in = lines[6];
    CHECK(mdAt(in, 0).first == none);
    CHECK(mdAt(in, in.text.find("`code`")).first == A::Pre);
    CHECK(mdAt(in, in.text.find("bold")).second && mdAt(in, in.text.find("bold")).first == none);
    CHECK(!mdAt(in, in.text.find(" and *em*")).second);
    CHECK(mdAt(in, in.text.find("em*")).first == A::Emphasis);
    CHECK(mdAt(in, in.text.find("[a link]")).first == A::Link);
    CHECK(mdAt(in, in.text.find("(http")).first == A::Muted);
    CHECK(mdAt(lines[7], 0).first == A::Bullet && mdAt(lines[7], 2).first == none);
    CHECK(mdAt(lines[8], 0).first == A::Bullet && mdAt(lines[8], 2).first == A::Bullet && mdAt(lines[8], 4).first == none);
    CHECK(mdAt(lines[9], 2).first == A::Bullet && mdAt(lines[9], 6).first == none);
    CHECK(mdAt(lines[10], 0).first == A::Bullet && mdAt(lines[10], 2).first == A::Quote);
    for (int k = 11; k <= 13; ++k) CHECK(mdAt(lines[k], 0).first == A::Pre);
    CHECK(mdAt(lines[14], 0).first == A::Muted);
    CHECK(lines[15].text == "snake_case_name stays" && lines[15].spans.empty());
    // The ** of bold aren't emphasis; emphasis next to bold still is.
    const auto mix = hl::highlight(L::Markdown, "**b** and *e* and ***both***");
    CHECK(mdAt(mix[0], 0) == std::make_pair(none, true));
    CHECK(mdAt(mix[0], 3) == std::make_pair(none, true));
    CHECK(mdAt(mix[0], mix[0].text.find("*e*")).first == A::Emphasis);
}

static void testHighlighters() {
    using A = gem::AnsiStyle;
    using L = hl::Lang;
    const uint32_t none = A::kDefault;
    // Gemtext.
    auto g = hl::highlight(L::Gemtext, "#Title\n=> gemini://x.org/ A label\n* item\n> q\n```\n# pre\n```\nplain");
    CHECK(g.size() == 8);
    CHECK(mdAt(g[0], 0) == std::make_pair(uint32_t(A::H1), true));
    CHECK(mdAt(g[1], 0).first == A::Bullet && mdAt(g[1], 3).first == A::Link && mdAt(g[1], g[1].text.find("A label")).first == none);
    CHECK(mdAt(g[2], 0).first == A::Bullet && mdAt(g[3], 2).first == A::Quote);
    CHECK(mdAt(g[5], 0).first == A::Pre && g[7].spans.empty());
    // Config.
    auto c = hl::highlight(L::Config, "; comment\n[atmosphere]\nkey = u32!0x1\nname=\"x y\"\nport: 22\non = true\nHost box");
    CHECK(mdAt(c[0], 0).first == A::Muted);
    CHECK(mdAt(c[1], 0) == std::make_pair(uint32_t(A::H1), true));
    CHECK(mdAt(c[2], 0).first == A::H2 && mdAt(c[2], 4).first == A::Muted && mdAt(c[2], 6).first == A::Muted &&
          mdAt(c[2], 10).first == A::H3);
    CHECK(mdAt(c[3], 5).first == A::Pre);
    CHECK(mdAt(c[4], 0).first == A::H2 && mdAt(c[4], 6).first == A::H3);
    CHECK(mdAt(c[5], 5).first == A::Emphasis);
    CHECK(mdAt(c[6], 0).first == A::H2 && mdAt(c[6], 5).first == none);
    // Logs.
    auto l = hl::highlight(L::Log, "2026-12-12 17:00:01 ERROR: disk at 0x1F failed\n[warn] low\n[   12.345678] usb 1-1: new\nINFO ok; terror");
    CHECK(mdAt(l[0], 0).first == A::Muted && mdAt(l[0], 11).first == A::Muted);
    CHECK(mdAt(l[0], 20) == std::make_pair(uint32_t(A::Removed), true));
    CHECK(mdAt(l[0], l[0].text.find("0x1F")).first == A::H3 && mdAt(l[0], l[0].text.find("failed")).first == A::Removed);
    CHECK(mdAt(l[1], 1).first == A::Warning && mdAt(l[2], 0).first == A::Muted && mdAt(l[2], 16).first == none);
    CHECK(mdAt(l[3], 0).first == A::Link && mdAt(l[3], l[3].text.find("terror")).first == none);
    // Diffs.
    auto d = hl::highlight(L::Diff, "diff --git a/x b/x\nindex 1..2 100644\n--- a/x\n+++ b/x\n@@ -1,2 +1,2 @@ int f()\n ctx\n-old\n--- also removed\n+new\n\\ No newline at end of file");
    CHECK(mdAt(d[0], 0).first == A::H1 && mdAt(d[1], 0).first == A::Muted);
    CHECK(mdAt(d[2], 0) == std::make_pair(none, true) && mdAt(d[3], 0) == std::make_pair(none, true));
    CHECK(mdAt(d[4], 0).first == A::Link && mdAt(d[4], d[4].text.find("int")).first == A::Muted);
    CHECK(d[5].spans.empty() && mdAt(d[6], 0).first == A::Removed && mdAt(d[7], 0).first == A::Removed);
    CHECK(mdAt(d[8], 0).first == A::Added && mdAt(d[9], 0).first == A::Muted);
    // Anything else is plain text, ANSI colours kept.
    auto plain = hl::highlight(L::None, "\x1b[31mred\x1b[0m");
    CHECK(plain[0].text == "red" && !plain[0].spans.empty());
}

static void testCursorMoves() {
    {   // ZR + D-pad commits the pending character, then moves.
        Sim s;
        s.press(South);
        s.hold(ZR);
        s.press(DLeft);
        s.press(DRight);
        s.press(DDown);
        CHECK(s.out == "a<L><R><D>");
    }
    {   // Holding a direction auto-repeats.
        Sim s;
        s.hold(ZR);
        s.hold(DLeft);
        s.wait(500);  // past the repeat delay
        s.wait(50);
        s.release(DLeft);
        int moves = 0;
        for (size_t i = s.out.find("<L>"); i != std::string::npos; i = s.out.find("<L>", i + 1)) ++moves;
        CHECK(moves >= 2);
    }
    {   // Without ZR the D-pad still types.
        Sim s;
        s.press(DLeft);
        CHECK(s.tap.pendingText() == "p" && s.out.empty());
    }
}

static void testEditingAtCursor() {
    TextBuffer b;
    b.setText("hello world");
    b.end();               // cursor at the end of line 1
    for (int i = 0; i < 6; ++i) b.left();
    b.insert(",");
    CHECK(b.text() == "hello, world");
    b.backspace();
    CHECK(b.text() == "hello world");
    b.newline();
    CHECK(b.text() == "hello\n world" && b.line() == 1 && b.column() == 0);

}

static void testLayout() {
    TextBuffer b;
    b.setText("abcdef\ngh");
    MultiTap tap;
    EditorView v;
    v.lines = &b.lines();
    v.tap = &tap;

    v.cursorLine = 0; v.cursorCol = 2;
    auto L = v.layout(4);  // "abcd" "ef" "gh"
    CHECK(L.rows.size() == 3 && L.cursorRow == 0 && L.cursorX == 2);
    CHECK(L.rowText(L.rows[1]) == "ef");

    v.cursorCol = 4;       // wraps onto the second row
    L = v.layout(4);
    CHECK(L.cursorRow == 1 && L.cursorX == 0);

    b.setText("abcd");     // cursor at the end of a full row gets its own row
    v.cursorLine = 0; v.cursorCol = 4;
    L = v.layout(4);
    CHECK(L.rows.size() == 2 && L.cursorRow == 1 && L.cursorX == 0);
}

static void testUrl() {
    using gem::Url;
    // RFC 3986 section 5.4 reference resolution examples (adapted to gemini:).
    Url base = Url::parse("gemini://a/b/c/d;p?q");
    struct Case { const char* ref; const char* want; };
    const Case cases[] = {
        {"g", "gemini://a/b/c/g"},        {"./g", "gemini://a/b/c/g"},     {"g/", "gemini://a/b/c/g/"},
        {"/g", "gemini://a/g"},           {"//g", "gemini://g/"},          {"?y", "gemini://a/b/c/d;p?y"},
        {"g?y", "gemini://a/b/c/g?y"},    {"#s", "gemini://a/b/c/d;p?q"},  {"", "gemini://a/b/c/d;p?q"},
        {".", "gemini://a/b/c/"},         {"./", "gemini://a/b/c/"},       {"..", "gemini://a/b/"},
        {"../", "gemini://a/b/"},         {"../g", "gemini://a/b/g"},      {"../..", "gemini://a/"},
        {"../../g", "gemini://a/g"},      {"../../../g", "gemini://a/g"},  {"/./g", "gemini://a/g"},
        {"g.", "gemini://a/b/c/g."},      {"./../g", "gemini://a/b/g"},    {"g;x=1/../y", "gemini://a/b/c/y"},
        {"https://x.org/p", "https://x.org/p"},
    };
    for (const Case& c : cases) {
        std::string got = base.resolve(c.ref).str();
        if (got != c.want) std::printf("  resolve(\"%s\") = %s, want %s\n", c.ref, got.c_str(), c.want);
        CHECK(got == c.want);
    }
    Url u = Url::parse("GEMINI://Example.ORG:1965");
    CHECK(u.str() == "gemini://example.org/" && u.portNumber() == 1965 && u.hostPort() == "example.org:1965");
    CHECK(Url::parse("gemini://h:7000/x").portNumber() == 7000);
    CHECK(Url::parse("about:home").scheme == "about" && Url::parse("about:home").path == "home");
    CHECK(!Url::parse("no scheme here").valid());
    CHECK(gem::percentEncode("a b/ç?") == "a%20b%2F%C3%A7%3F");

    // ZR + Y: one level up, then home.
    CHECK(gem::parentUrl("gemini://h/a/b.gmi") == "gemini://h/a/");
    CHECK(gem::parentUrl("gemini://h/a/") == "gemini://h/");
    CHECK(gem::parentUrl("gemini://h:1966/a") == "gemini://h:1966/");
    CHECK(gem::parentUrl("gemini://h/") == "about:home");
    CHECK(gem::parentUrl("gemini://h") == "about:home");
    CHECK(gem::parentUrl("gemini://h/search?x") == "gemini://h/search");
    CHECK(gem::parentUrl("about:home") == "about:home");
}

static void testGemtext() {
    auto lines = gem::parseGemtext(
        "# Title\n## Sub\n### Small\ntext line\n=> gemini://x.org/ Label here\n=>/rel\n=>  \n* item\n> quote\n"
        "```alt\n# not a heading\n=> not a link\n```\nafter\r\n");
    using L = gem::Line;
    CHECK(lines.size() == 12);
    CHECK(lines[0].kind == L::H1 && lines[0].text == "Title");
    CHECK(lines[1].kind == L::H2 && lines[2].kind == L::H3);
    CHECK(lines[3].kind == L::Text && lines[3].text == "text line");
    CHECK(lines[4].kind == L::Link && lines[4].url == "gemini://x.org/" && lines[4].text == "Label here");
    CHECK(lines[5].kind == L::Link && lines[5].url == "/rel" && lines[5].text == "/rel");
    CHECK(lines[6].kind == L::Text);  // "=>" with no URL
    CHECK(lines[7].kind == L::Item && lines[7].text == "item");
    CHECK(lines[8].kind == L::Quote && lines[8].text == "quote");
    CHECK(lines[9].kind == L::Pre && lines[9].text == "# not a heading");
    CHECK(lines[10].kind == L::Pre && lines[10].text == "=> not a link");
    CHECK(lines[11].kind == L::Text && lines[11].text == "after");
}

static void testBookmarks() {
    using B = gem::Bookmarks;
    // Notes, titles and blocks written by hand survive every change.
    const std::string file =
        "# My links\na note\n\n=> gemini://a/ A\n=>gemini://b/\n\n## News\nabout news\n=> gemini://c/  C c\n\n### Empty\n"
        "```\n## not a group\n=> gemini://no/ no\n```\n";
    B b = B::parse(file);
    CHECK(b.str() == file);
    CHECK(b.count() == 3 && b.find("gemini://c/") == 2 && b.find("gemini://no/") == -1);
    CHECK(b.name(1) == "gemini://b/" && b.name(2) == "C c");
    CHECK(!b.grouped(0) && b.group(2) == "News");
    CHECK(b.page() == "=> gemini://a/ A\n=> gemini://b/ gemini://b/\n\n### News\n=> gemini://c/ C c\n\n### Empty\n");

    // New ones go after those in no group.
    CHECK(b.add("gemini://n/", "New") == 2);
    CHECK(!b.grouped(2) && b.group(3) == "News");
    b.remove(2);
    CHECK(b.str() == file);

    // Moving: past a bookmark, past titles and into groups, and at the ends.
    CHECK(b.move(0, -1) == 0 && b.str() == file);
    CHECK(b.move(0, 1) == 1 && b.url(0) == "gemini://b/");
    CHECK(b.move(1, 1) == 1 && b.group(1) == "News" && b.url(1) == "gemini://a/");
    CHECK(b.move(1, 1) == 2 && b.group(2) == "News" && b.url(1) == "gemini://c/");
    CHECK(b.move(2, 1) == 2 && b.group(2) == "Empty");
    CHECK(b.move(2, 1) == 2 && b.group(2) == "Empty");
    CHECK(b.move(2, -1) == 2 && b.group(2) == "News");
    CHECK(b.move(2, -1) == 1 && b.group(1) == "News");
    CHECK(b.move(1, -1) == 1 && !b.grouped(1));
    CHECK(b.move(1, -1) == 0);
    CHECK(b.str() == file);

    // Groups: a new one at the end, an existing one, renamed and removed.
    B g = B::parse("=> gemini://a/ A\n=> gemini://b/ B\n");
    CHECK(g.moveToGroup(0, "One") == 1);
    CHECK(g.str() == "=> gemini://b/ B\n\n## One\n=> gemini://a/ A\n");
    CHECK(g.moveToGroup(0, "One") == 1 && g.group(0) == "One" && g.url(1) == "gemini://b/");
    CHECK(g.add("gemini://n/", "") == 0 && g.name(0) == "gemini://n/" && !g.grouped(0));
    g.renameGroup(1, "Two");
    CHECK(g.group(2) == "Two");
    g.removeGroup(1);
    CHECK(g.count() == 3 && !g.grouped(2));
    g.rename(1, "Other");
    CHECK(g.name(1) == "Other" && B::parse(g.str()) == g);

    // Nothing at all, Windows line ends, no last line end, an open block.
    B e = B::parse("");
    CHECK(e.count() == 0 && e.str().empty() && e.add("gemini://a/", "A") == 0);
    CHECK(B::parse("## G\r\n=> gemini://a/ A").str() == "## G\n=> gemini://a/ A\n");
    B o = B::parse("=> gemini://a/ A\n```\nopen");
    o.moveToGroup(0, "G");
    CHECK(B::parse(o.str()).group(0) == "G");
}

// Nintendo pads put A on the right: confirm/back, the ZR newline/backspace
// commands and the on-screen labels all follow the active layout.
static void testPadLayout() {
    const PadLayout savedDetected = detectedPadLayout();
    const PadLayoutChoice savedChoice = padLayoutChoice();
    setPadLayoutChoice(PadLayoutChoice::Auto);
    setDetectedPadLayout(PadLayout::Xbox);
    CHECK(confirmBtn() == South && backBtn() == East);
    CHECK(std::string(btnLabel(South)) == "A" && std::string(btnLabel(North)) == "Y");
    CHECK(MultiTap::commands()[0].button == South && MultiTap::commands()[1].button == East);

    setDetectedPadLayout(PadLayout::Nintendo);
    CHECK(confirmBtn() == East && backBtn() == South);
    CHECK(std::string(btnLabel(East)) == "A" && std::string(btnLabel(North)) == "X");
    CHECK(std::string(btnLabel(ZR)) == "ZR");
    CHECK(MultiTap::commands()[0].button == East && MultiTap::commands()[1].button == South);
    {   // ZR + right button is a newline, ZR + bottom a backspace.
        Sim s;
        s.press(South);
        s.hold(ZR);
        s.press(East);
        s.press(South);
        CHECK(s.out == "a\n<BS>");
    }

    // The settings choice overrides what was detected, either way.
    setPadLayoutChoice(PadLayoutChoice::Xbox);
    CHECK(padLayout() == PadLayout::Xbox && confirmBtn() == South);
    setDetectedPadLayout(PadLayout::Xbox);
    setPadLayoutChoice(PadLayoutChoice::Nintendo);
    CHECK(padLayout() == PadLayout::Nintendo && confirmBtn() == East);

    setDetectedPadLayout(savedDetected);
    setPadLayoutChoice(savedChoice);
}

// The letter layout and commit delay settings.
static void testLetterSettings() {
    const auto savedLayout = MultiTap::letterLayout();
    const uint32_t savedMs = MultiTap::commitMs();
    for (auto layout : {MultiTap::LetterLayout::Abc, MultiTap::LetterLayout::Nrst}) {
        MultiTap::setLetterLayout(layout);
        int seen[128] = {};
        for (const auto& g : MultiTap::letters())
            for (const char* c = g.chars; *c; ++c) seen[(unsigned char)*c]++;
        for (int c = 'a'; c <= 'z'; ++c) CHECK(seen[c] == 1);
    }
    {   // nrst: e on the bottom face button, n h b q on D-pad right.
        MultiTap::setLetterLayout(MultiTap::LetterLayout::Nrst);
        Sim s;
        s.press(South);
        s.press(DRight, 2);
        s.press(South);
        s.wait(1000);
        CHECK(s.out == "ehe");
    }
    {   // A shorter commit delay commits sooner.
        MultiTap::setLetterLayout(MultiTap::LetterLayout::Abc);
        MultiTap::setCommitMs(500);
        Sim s;
        s.press(South);
        s.wait(400);
        CHECK(s.out.empty());
        s.wait(100);
        CHECK(s.out == "a");
    }
    MultiTap::setLetterLayout(savedLayout);
    MultiTap::setCommitMs(savedMs);
}

// Typing tutor: lesson plans, lesson text and a session's results.
// QR codes: smallest version that fits, fixed patterns where they belong.
// (Decoding was checked against a real scanner, Apple's Vision framework.)
static void testQr() {
    CHECK(qr::encode("").size == 21);                     // version 1
    CHECK(qr::encode(std::string(14, 'a')).size == 21);   // version 1-M holds 14 bytes
    CHECK(qr::encode(std::string(15, 'a')).size == 25);   // ... and 15 need version 2
    const qr::Code c = qr::encode("https://example.com");
    CHECK(c.size == 25 && c.modules.size() == 625);
    for (auto [fx, fy] : {std::pair{0, 0}, {c.size - 7, 0}, {0, c.size - 7}}) {  // finder patterns
        CHECK(c.dark(fx, fy) && c.dark(fx + 6, fy + 6) && !c.dark(fx + 1, fy + 1) && c.dark(fx + 3, fy + 3));
    }
    CHECK(!c.dark(7, 0) && !c.dark(0, 7));  // separators
    for (int i = 8; i < c.size - 8; ++i) CHECK(c.dark(i, 6) == (i % 2 == 0) && c.dark(6, i) == (i % 2 == 0));  // timing
    CHECK(c.dark(8, c.size - 8));            // the dark module
    CHECK(c.modules == qr::encode("https://example.com").modules);
    const qr::Code big = qr::encode(std::string(300, 'x'));  // version 7 and up carry version information
    CHECK(big.size >= 45 && big.size == qr::encode(std::string(300, 'y')).size);
    CHECK(qr::encode(std::string(2331, 'z')).size == 177);  // version 40-M holds 2331 bytes
    CHECK(qr::encode(std::string(2332, 'z')).size == 0);
}

static void testTutor() {
    const auto saved = MultiTap::letterLayout();
    for (auto layout : {MultiTap::LetterLayout::Abc, MultiTap::LetterLayout::Nrst}) {
        MultiTap::setLetterLayout(layout);
        const auto ls = tutor::lessons(MultiTap::letters());
        CHECK(ls.size() == 8);
        CHECK(ls.front().fresh.size() == 4);  // the face buttons' one-press letters
        CHECK(ls.back().letters.size() == 26);
        for (char c : ls.front().fresh) CHECK(tutor::pressesFor(MultiTap::letters(), c) == 1);
        // The second lesson has every other one-press letter: the D-pad's.
        CHECK(ls[1].fresh.size() == 4);
        for (char c : ls[1].fresh) CHECK(tutor::pressesFor(MultiTap::letters(), c) == 1);
    }
    MultiTap::setLetterLayout(MultiTap::LetterLayout::Nrst);
    const auto ls = tutor::lessons(MultiTap::letters());
    CHECK(ls[0].fresh == "eaoi");  // face buttons, one press each, most common first
    CHECK(ls[1].fresh == "tnsr");  // then the D-pad's one-press letters
    CHECK(ls[2].fresh == "duwp");  // the face buttons' second presses
    CHECK(ls[3].letters.size() == 16);  // and the rest of their letters
    CHECK(ls[4].fresh == "hlc");
    // Progress saved against an older plan moves to a lesson with the same letters.
    const auto plan1 = tutor::lessons(MultiTap::letters(), 1);
    CHECK(plan1.size() == 7 && plan1[0].fresh == "etaoinsr");
    CHECK(tutor::sameProgress(plan1, 0, ls) == 1);
    const auto plan2 = tutor::lessons(MultiTap::letters(), 2);
    CHECK(plan2[1].fresh == "duwp" && plan2[3].fresh == "tnsr");
    CHECK(tutor::sameProgress(plan2, 1, ls) == 2);  // learning duwp: the lesson that adds them
    CHECK(tutor::sameProgress(plan2, 3, ls) == 3);  // past tnsr: all four warm-ups done
    CHECK(tutor::sameProgress(plan2, 4, ls) == 4);
    CHECK(tutor::buttonFor(MultiTap::letters(), 'h') == DRight && tutor::pressesFor(MultiTap::letters(), 'h') == 2);
    CHECK(tutor::buttonFor(MultiTap::letters(), ' ') == R && tutor::pressesFor(MultiTap::letters(), ' ') == 1);

    {   // Text: only the lesson's letters, its new ones used, same for a seed.
        const std::vector<std::string> words = {"stone", "rain", "hold", "old", "the", "zebra", "lid", "a"};
        const std::string t = tutor::makeText(ls[4], words, 42, 80);
        CHECK(t.size() >= 80);
        CHECK(t.find_first_not_of(ls[4].letters + " ") == std::string::npos);
        CHECK(t.find_first_of("hlc") != std::string::npos);
        CHECK(t == tutor::makeText(ls[4], words, 42, 80));
        CHECK(t.find("zebra") == std::string::npos);
        // No words at all: drills of the lesson's letters.
        const std::string d = tutor::makeText(ls[0], {}, 7, 40);
        CHECK(d.size() >= 40 && d.find_first_not_of(ls[0].letters + " ") == std::string::npos);
    }
    {   // Session: a wrong character doesn't advance and costs accuracy.
        tutor::Session s;
        s.start("et a", MultiTap::letters(), 0);   // e=1, t=1, space=1, a=1 press
        CHECK(!s.hintDue(1000) && s.hintDue(1500));
        s.press(100);
        CHECK(s.type("e", 1100) && s.pos() == 1);
        s.press(1200); s.press(1300);
        CHECK(!s.type("m", 2300) && s.pos() == 1 && s.lastWrong() == "m");
        s.press(2400);
        CHECK(s.type("t", 3400));
        CHECK(s.hintDue(4900));
        s.hintShown(); s.hintShown();          // counted once per character
        s.press(5000); CHECK(s.type(" ", 5000));
        s.press(5100); CHECK(s.type("a", 6100) && s.done());
        const tutor::Result r = s.result();
        CHECK(r.errors == 1 && r.hints == 1);
        CHECK(r.accuracy > 0.79 && r.accuracy < 0.81);  // 4 of 5
        CHECK(!r.passed);
        CHECK(r.presses == 6 / 4.0 && r.minPresses == 1.0);
        CHECK(r.wpm > 7.9 && r.wpm < 8.1);  // 4 characters (0.8 words) in 6 s
    }
    MultiTap::setLetterLayout(saved);
}

// The nxlink side of the protocol, as switch-tools' nxlink speaks it.
// `cut` stops after that many compressed chunks (an interrupted transfer).
static int nxlinkSend(int port, const std::string& name, const std::string& data,
                      const std::vector<std::string>& args, int cut = -1) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, (sockaddr*)&a, sizeof a) != 0) return -100;
    auto u32 = [&](uint32_t v) {
        unsigned char b[4] = {(unsigned char)v, (unsigned char)(v >> 8), (unsigned char)(v >> 16),
                              (unsigned char)(v >> 24)};
        send(fd, b, 4, MSG_NOSIGNAL);
    };
    auto r32 = [&]() -> int {
        unsigned char b[4];
        size_t got = 0;
        while (got < 4) {
            ssize_t n = recv(fd, b + got, 4 - got, 0);
            if (n <= 0) return -200;
            got += (size_t)n;
        }
        return (int)(b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24);
    };
    u32((uint32_t)name.size());
    send(fd, name.data(), name.size(), MSG_NOSIGNAL);
    u32((uint32_t)data.size());
    int response = r32();
    if (response != 0) {
        close(fd);
        return response;
    }
    // Compress, then send in 16 KiB chunks like nxlink.
    uLongf zlen = compressBound(data.size());
    std::vector<unsigned char> z(zlen);
    compress(z.data(), &zlen, (const Bytef*)data.data(), data.size());
    int chunks = 0;
    for (size_t off = 0; off < zlen; off += 16384, ++chunks) {
        if (chunks == cut) {
            close(fd);
            return -300;
        }
        const uint32_t n = (uint32_t)std::min<size_t>(16384, zlen - off);
        u32(n);
        send(fd, z.data() + off, n, MSG_NOSIGNAL);
    }
    response = r32();
    std::string cmd;
    for (const auto& s : args) cmd += s + '\0';
    u32((uint32_t)cmd.size());
    send(fd, cmd.data(), cmd.size(), MSG_NOSIGNAL);
    shutdown(fd, SHUT_WR);
    char c;
    while (recv(fd, &c, 1, 0) > 0) {}  // until the listener hangs up
    close(fd);
    return response;
}

static std::optional<netload::Event> waitEvent(netload::Listener& l) {
    for (int i = 0; i < 500; ++i) {
        if (auto e = l.poll()) return e;
        usleep(10000);
    }
    return std::nullopt;
}

static void testNetload() {
    char tmpl[] = "/tmp/padshell-netload-XXXXXX";
    const std::string dir = std::string(mkdtemp(tmpl)) + "/";
    std::vector<std::string> asked;
    netload::Listener l([&](const std::string& name) -> std::string {
        asked.push_back(name);
        return name == "refuse.nro" ? "" : dir + name;
    }, 0);
    CHECK(l.ok());
    if (!l.ok()) return;

    // Incompressible-ish data spanning several chunks.
    std::string data;
    uint32_t x = 12345;
    for (int i = 0; i < 200000; ++i) {
        x = x * 1103515245 + 12345;
        data += (char)(x >> 24);
    }
    CHECK(nxlinkSend(l.port(), "build-switch/app.nro", data, {"build-switch/app.nro", "--flag"}) == 0);
    auto e = waitEvent(l);
    CHECK(e && e->ok);
    if (e) {
        CHECK(e->name == "app.nro");  // the directory part is dropped
        CHECK(e->path == dir + "app.nro");
        CHECK(e->args.size() == 2 && e->args[1] == "--flag");
        CHECK(e->host == htonl(INADDR_LOOPBACK));
    }
    std::string got;
    if (FILE* f = std::fopen((dir + "app.nro").c_str(), "rb")) {
        char buf[4096];
        size_t n;
        while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) got.append(buf, n);
        std::fclose(f);
    }
    CHECK(got == data);
    CHECK(access((dir + "app.nro.part").c_str(), F_OK) != 0);

    // A second send replaces the file.
    CHECK(nxlinkSend(l.port(), "app.nro", "short", {}) == 0);
    e = waitEvent(l);
    CHECK(e && e->ok && e->args.empty());
    std::FILE* f = std::fopen((dir + "app.nro").c_str(), "rb");
    char small[16] = {};
    CHECK(f && std::fread(small, 1, sizeof small, f) == 5 && std::string(small) == "short");
    if (f) std::fclose(f);

    // Refused by the target callback: nxlink gets -3, nothing is written.
    CHECK(nxlinkSend(l.port(), "refuse.nro", "x", {}) == -3);
    e = waitEvent(l);
    CHECK(e && !e->ok);
    CHECK(access((dir + "refuse.nro").c_str(), F_OK) != 0);

    // Cut off mid-transfer: an error, and no partial file left behind.
    CHECK(nxlinkSend(l.port(), "cut.nro", data, {}, 2) == -300);
    e = waitEvent(l);
    CHECK(e && !e->ok);
    CHECK(access((dir + "cut.nro").c_str(), F_OK) != 0);
    CHECK(access((dir + "cut.nro.part").c_str(), F_OK) != 0);

    // Nonsense names never reach the callback.
    asked.clear();
    CHECK(nxlinkSend(l.port(), "dir/..", "x", {}) == -3);
    e = waitEvent(l);
    CHECK(e && !e->ok && asked.empty());

    // After its sockets fail (as after a Switch's sleep) it listens again,
    // on the same port.
    l.breakForTest();
    usleep(600 * 1000);  // the worker notices within a poll
    CHECK(nxlinkSend(l.port(), "again.nro", "back", {}) == 0);
    e = waitEvent(l);
    CHECK(e && e->ok && e->path == dir + "again.nro");
}

static void testWeather() {
    json::Value v;
    std::string err;
    CHECK(json::parse(R"({"a":[1,2.5,-3e2],"b":{"c":"xé\n😀"},"t":true,"n":null})", v, &err));
    CHECK(v["a"].items().size() == 3 && v["a"][1].number() == 2.5 && v["a"][2].number() == -300);
    CHECK(v["b"]["c"].string() == "x\xc3\xa9\n\xf0\x9f\x98\x80");
    CHECK(v["missing"]["deeper"][3].number(7) == 7);
    CHECK(!json::parse("{\"a\":1,}", v, &err) && !err.empty());
    CHECK(!json::parse("[1,2", v));

    https::Response r;
    CHECK(https::parseResponse("HTTP/1.1 304 Not Modified\r\nExpires: Thu, 10 Dec 2026 12:30:00 GMT\r\n\r\n", r));
    CHECK(r.status == 304 && r.header("expires") == "Thu, 10 Dec 2026 12:30:00 GMT");
    CHECK(https::parseDate(r.header("expires")) == https::unixTime(2026, 12, 10, 12, 30, 0));
    CHECK(https::unixTime(1970, 1, 2, 0, 0, 0) == 86400);

    double lat, lon;
    CHECK(weather::parseCoords("38.72, -9.14", lat, lon) && lat == 38.72 && lon == -9.14);
    CHECK(weather::parseCoords("60.1 10.7", lat, lon) && lon == 10.7);
    CHECK(!weather::parseCoords("91, 0", lat, lon) && !weather::parseCoords("lisbon", lat, lon));
    CHECK(weather::describe("lightrainshowers_day") == "light rain showers");
    CHECK(weather::describe("partlycloudy_night") == "partly cloudy");
    CHECK(weather::compass(0) == "N" && weather::compass(225) == "SW" && weather::compass(350) == "N");

    const std::string fc = R"({"properties":{"meta":{"updated_at":"2026-12-10T10:00:00Z"},"timeseries":[
      {"time":"2026-12-10T10:00:00Z","data":{"instant":{"details":{"air_temperature":12.5,"wind_speed":3.1,
        "wind_from_direction":200,"relative_humidity":80}},"next_1_hours":{"summary":{"symbol_code":"rain"},
        "details":{"precipitation_amount":0.4}},"next_6_hours":{"summary":{"symbol_code":"cloudy"}}}},
      {"time":"2026-12-10T11:00:00Z","data":{"instant":{"details":{"air_temperature":14}}}},
      {"time":"2026-12-11T12:00:00Z","data":{"instant":{"details":{"air_temperature":9}},
        "next_6_hours":{"summary":{"symbol_code":"fair_day"},"details":{"precipitation_amount":1.5}}}}]}})";
    weather::Forecast f;
    CHECK(weather::parseForecast(fc, f, &err));
    CHECK(f.points.size() == 3 && f.updated == https::unixTime(2026, 12, 10, 10, 0, 0));
    CHECK(f.points[0].temp == 12.5f && f.points[0].symbol1 == "rain" && f.points[0].precip1 == 0.4f);
    CHECK(std::isnan(f.points[1].wind) && f.points[2].symbol6 == "fair_day");
    const auto d = weather::days(f, https::unixTime(2026, 12, 10, 10, 30, 0), 0, 7);
    CHECK(d.size() == 2 && d[0].min == 12.5f && d[0].max == 14 && d[1].max == 9);
    CHECK(d[1].symbol == "fair_day");

    // Sunrise and sunset: Lisbon on 2026-12-13 (07:46 and 17:13 UTC by the
    // almanac), none in Tromsø's polar night, a short night in Oslo in June.
    const long long day = https::unixTime(2026, 12, 13, 0, 0, 0);
    const auto lis = weather::sunEvents(38.72, -9.14, day, day + 86400);
    CHECK(lis.size() == 2 && lis[0].rise && !lis[1].rise);
    CHECK(std::llabs(lis[0].time - https::unixTime(2026, 12, 13, 7, 46, 0)) < 240);
    CHECK(std::llabs(lis[1].time - https::unixTime(2026, 12, 13, 17, 13, 0)) < 240);
    CHECK(weather::sunEvents(69.65, 18.96, day, day + 86400).empty());
    const long long june = https::unixTime(2026, 6, 21, 0, 0, 0);
    const auto osl = weather::sunEvents(59.91, 10.75, june, june + 86400);
    CHECK(osl.size() == 2 && osl[0].rise && osl[1].time - osl[0].time > 18 * 3600);
}

static void testRadioParsing() {
    radio::Head h = radio::parseHead(
        "HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nicy-name: Groove Salad\r\nicy-metaint: 45000\r\n\r\n");
    CHECK(h.status == 200 && h.contentType == "audio/mpeg" && h.metaint == 45000 && h.name == "Groove Salad");
    h = radio::parseHead("ICY 200 OK\r\nicy-metaint:16\r\n");  // old SHOUTcast
    CHECK(h.status == 200 && h.metaint == 16);
    h = radio::parseHead("HTTP/1.1 302 Found\r\nLocation: http://x.example/s\r\n");
    CHECK(h.status == 302 && h.location == "http://x.example/s");

    CHECK(radio::streamTitle("StreamTitle='Boards of Canada - Roygbiv';StreamUrl='';") == "Boards of Canada - Roygbiv");
    CHECK(radio::streamTitle("StreamTitle='Don't Stop';") == "Don't Stop");  // quotes inside
    CHECK(radio::streamTitle("StreamUrl='x';").empty());
    // Venice Classic Radio's titles: UTF-8 encoded twice.
    CHECK(radio::streamTitle("StreamTitle='(Budapest - \xc3\x83\xc2\x81rp\xc3\x83\xc2\xa1" "d Jo\xc3\x83\xc2\xb3)';") ==
          "(Budapest - \xc3\x81rp\xc3\xa1" "d Jo\xc3\xb3)");
    CHECK(radio::fixEncoding("caf\xc3\xa9") == "caf\xc3\xa9");                       // UTF-8 as it is
    CHECK(radio::fixEncoding("caf\xe9 \x93x\x94") == "caf\xc3\xa9 \xe2\x80\x9cx\xe2\x80\x9d");  // Windows-1252
    CHECK(radio::fixEncoding("don\xc3\xa2\xe2\x82\xac\xe2\x84\xa2t") == "don\xe2\x80\x99t");  // ’ through 1252
    CHECK(radio::fixEncoding("\xc3\x83 x") == "\xc3\x83 x");                          // a real Ã stays

    // A stream with metaint 4: 4 audio bytes, a metadata block, 4 more.
    std::string meta = "StreamTitle='A - B';";
    while (meta.size() % 16) meta += '\0';
    std::string stream = "abcd";
    stream += (char)(meta.size() / 16);
    stream += meta;
    stream += "efgh";
    stream += '\0';  // an empty metadata block
    stream += "ij";
    // Fed in every split, byte by byte, the audio and title come out the same.
    for (size_t chunk : {1, 3, 7, 100}) {
        radio::IcyDemux d(4);
        std::vector<unsigned char> audio;
        std::string title;
        for (size_t i = 0; i < stream.size(); i += chunk) {
            d.feed((const unsigned char*)stream.data() + i, std::min(chunk, stream.size() - i), audio);
            if (d.hasTitle()) title = d.takeTitle();
        }
        CHECK(std::string(audio.begin(), audio.end()) == "abcdefghij");
        CHECK(title == "A - B");
    }
    // Rainwave: titles from its API, the channel from the stream's mount.
    CHECK(radio::rainwaveSid("http://allstream.rainwave.cc:8000/all.mp3") == 5);
    CHECK(radio::rainwaveSid("http://allrelays.rainwave.cc/chill.mp3") == 6);
    CHECK(radio::rainwaveSid("http://gamestream.rainwave.cc:8000/game.mp3") == 1);
    CHECK(radio::rainwaveSid("http://ice2.somafm.com/all.mp3") == 0);
    CHECK(radio::rainwaveSid("http://notrainwave.cc/all.mp3") == 0);
    CHECK(radio::rainwaveSid("http://allrelays.rainwave.cc/other.mp3") == 0);
    {
        std::string t;
        long long left = -1;
        CHECK(radio::rainwaveNowPlaying(
            R"({"sched_current":{"end":1797436104,"songs":[{"title":"Midna's Lament",)"
            R"("albums":[{"name":"The Legend of Zelda: Twilight Princess"}],"artists":[{"name":"Koji Kondo"}]}]},)"
            R"("api_info":{"time":1797435965}})",
            t, left));
        CHECK(t == "The Legend of Zelda: Twilight Princess - Midna's Lament" && left == 139);
        CHECK(!radio::rainwaveNowPlaying(R"({"sched_current":{"songs":[]}})", t, left));
        CHECK(!radio::rainwaveNowPlaying("not json", t, left));
    }
    radio::IcyDemux plain(0);  // no metadata: everything is audio
    std::vector<unsigned char> audio;
    plain.feed((const unsigned char*)"xyz", 3, audio);
    CHECK(audio.size() == 3);

    // stations.ini: sections in order, mirrors kept in order, comments and
    // stations without a url skipped, CRLF and spaces around = fine.
    auto st = radio::parseStations(
        "# comment\r\n[Antena 3]\r\ndescription = Pop and rock\r\nurl=http://a/1\r\nurl = http://a/2\r\n"
        "; another\n[No URL]\ndescription=skipped\n\n[  Two  ]\nsource=x\nurl=http://b\nbogus line\n");
    CHECK(st.size() == 2);
    CHECK(st[0].name == "Antena 3" && st[0].description == "Pop and rock" && st[0].urls.size() == 2 &&
          st[0].urls[1] == "http://a/2");
    CHECK(st[1].name == "Two" && st[1].source == "x" && st[1].urls.size() == 1);
    CHECK(radio::parseStations("url=http://orphan\n[]\nurl=http://x\n").empty());
    // What it writes reads back the same.
    auto back = radio::parseStations(radio::formatStations(st));
    CHECK(back.size() == 2 && back[0].name == st[0].name && back[0].urls == st[0].urls &&
          back[1].source == "x" && back[0].description == st[0].description);
}

static void testFall() {
    // Only words made of the letters fall; the pool is padded with drills.
    fall::Game g;
    g.start({"tea", "eat", "ate", "tee", "zebra", "a"}, "aet", 1, 1000);
    uint32_t t = 1000;
    while (g.words().empty() && t < 5000) g.update(t += 50);
    CHECK(g.words().size() == 1);
    for (const auto& w : g.words()) CHECK(w.text.find_first_not_of("aet") == std::string::npos && w.text.size() >= 2);

    // Typing a word clears it: points for its length times the level.
    const std::string word = g.words()[0].text;
    CHECK(!g.type('z', t));  // no word starts with z: a miss
    CHECK(g.lastMiss() == t);
    for (char c : word) CHECK(g.type(c, t));
    CHECK(g.words().empty() && g.cleared() == 1 && g.score() == (int)word.size() * 10);
    CHECK(g.pops().size() == 1 && g.target() == -1);

    // The first letter locks onto the lowest word starting with it; then a
    // wrong letter misses without losing the target.
    g.start({"tea", "tee"}, "aet", 2, 0);
    t = 0;
    while (g.words().size() < 2 && t < 20000) g.update(t += 50);
    CHECK(g.words().size() == 2);
    const int lowest = g.words()[0].y > g.words()[1].y ? 0 : 1;
    if (g.words()[0].text[0] == g.words()[1].text[0]) {
        CHECK(g.type(g.words()[lowest].text[0], t) && g.target() == lowest);
        CHECK(!g.type('z', t) && g.target() == lowest);
    }

    // Words that land cost lives; at none the game is over and stops.
    g.start({"tea"}, "aet", 3, 0);
    t = 0;
    while (!g.over() && t < 200000) g.update(t += 100);
    CHECK(g.over() && g.lives() == 0 && g.words().empty() && g.endedAt() > 0);
    CHECK(!g.type('t', t));

    // A long pause (a menu) doesn't let words fall further than a tenth of a second.
    g.start({"tea"}, "aet", 4, 0);
    t = 0;
    while (g.words().empty()) g.update(t += 50);
    const float y = g.words()[0].y;
    g.update(t += 60000);
    CHECK(g.words()[0].y - y < 0.1f / fall::Game::fallSeconds(1) + 1e-4f);

    // Faster and more often with each level, within bounds.
    // Twice the speed: twice as far in the same time.
    fall::Game slow, fast;
    slow.start({"tea"}, "aet", 4, 0, 1.0f);
    fast.start({"tea"}, "aet", 4, 0, 2.0f);
    for (uint32_t t = 50; t <= 1000; t += 50) slow.update(t), fast.update(t);
    CHECK(!slow.words().empty() && !fast.words().empty());
    if (!slow.words().empty() && !fast.words().empty())
        CHECK(std::fabs(fast.words()[0].y - 2 * slow.words()[0].y) < 1e-3f);
    CHECK(fall::Game::fallSeconds(2) < fall::Game::fallSeconds(1) && fall::Game::fallSeconds(50) >= 6);
    CHECK(fall::Game::spawnSeconds(2) < fall::Game::spawnSeconds(1) && fall::Game::spawnSeconds(50) >= 1.3f);
}

static void testHoldUppercase() {
    const uint32_t savedCommit = MultiTap::commitMs();
    {   // Held past kHoldMs: the pending letter goes in as a capital at once.
        Sim s;
        s.hold(South);
        for (int i = 0; i < 20; ++i) s.frame();  // ~336 ms: not yet
        CHECK(s.out.empty() && s.tap.hasPending());
        for (int i = 0; i < 6; ++i) s.frame();   // past 400 ms
        CHECK(s.out == "A" && !s.tap.hasPending());
        s.release(South);
        s.wait(2000);
        CHECK(s.out == "A");  // nothing more on release
        // Cycle first, then hold the last press: that letter, capitalised.
        s.press(South);
        s.hold(South);
        for (int i = 0; i < 30; ++i) s.frame();
        CHECK(s.out == "AB");
        s.release(South);
        // The same button right after starts a fresh letter.
        s.press(South);
        s.wait(1100);
        CHECK(s.out == "ABa");
    }
    {   // Quick taps still cycle and commit in lowercase.
        Sim s;
        s.press(West, 2);
        s.wait(1100);
        CHECK(s.out == "e");
    }
    {   // With a commit delay shorter than the hold, a held letter doesn't
        // commit in lowercase first; released early, it commits as usual.
        MultiTap::setCommitMs(250);
        Sim s;
        s.hold(South);
        for (int i = 0; i < 18; ++i) s.frame();  // ~300 ms: past the commit delay
        CHECK(s.out.empty());
        s.release(South);
        s.wait(300);
        CHECK(s.out == "a");
        s.hold(South);
        for (int i = 0; i < 30; ++i) s.frame();
        CHECK(s.out == "aA");
        s.release(South);
    }
    {   // Symbols have no case: holding one does nothing special.
        MultiTap::setCommitMs(savedCommit);
        Sim s;
        s.hold(ZL);
        s.hold(South);
        for (int i = 0; i < 30; ++i) s.frame();
        CHECK(s.out.empty());
        s.release(South);
        s.release(ZL);
        CHECK(s.out == "1");
    }
    MultiTap::setCommitMs(savedCommit);
}

// SSH: "user@host:port" addresses, and the terminal parsing what a shell sends.
static void testSsh() {
    ssh::Target t;
    CHECK(ssh::Target::parse("dk@rpi.local", t) && t.user == "dk" && t.host == "rpi.local" && t.port == 22);
    CHECK(ssh::Target::parse(" padtest@localhost:2222 ", t) && t.user == "padtest" && t.port == 2222);
    CHECK(t.str() == "padtest@localhost:2222");
    CHECK(ssh::Target::parse("me@[::1]", t) && t.host == "[::1]" && t.port == 22);  // IPv6: no port parsed
    CHECK(ssh::Target::parse("host", t) && t.user.empty() && t.str() == "host");
    CHECK(!ssh::Target::parse("dk@", t));
    CHECK(!ssh::Target::parse("dk@host:0", t));

    // Saved connections: a round trip, and what a hand-edited file may hold.
    std::vector<ssh::Connection> cs(2);
    cs[0].name = "pi", cs[0].host = "rpi.local", cs[0].user = "dk", cs[0].password = " sp ace=d ";
    cs[1].name = "box", cs[1].host = "10.0.0.2", cs[1].user = "me", cs[1].port = 2222;
    auto back = ssh::parseConnections(ssh::formatConnections(cs));
    CHECK(back.size() == 2 && back[0].name == "pi" && back[0].password == " sp ace=d " && back[0].port == 22);
    CHECK(back[1].port == 2222 && back[1].password.empty() && back[1].where() == "me@10.0.0.2:2222");
    back = ssh::parseConnections("# hi\r\n[a]\r\nhost = h\r\nport=99999\r\nuser= u \r\n[no host]\nuser=x\n");
    CHECK(back.size() == 1 && back[0].host == "h" && back[0].user == "u" && back[0].port == 22);

    term::Terminal term(5, 20);
    term.feed("ab\x1b[31mc\x1b[0m\r\n\x1b[1mbold");
    CHECK(term.cell(0, 0).ch == 'a' && term.cell(0, 0).defaultFg);
    CHECK(term.cell(0, 2).ch == 'c' && !term.cell(0, 2).defaultFg && term.cell(0, 2).fg.r > 100);
    CHECK(term.cell(1, 0).ch == 'b' && term.cell(1, 0).bold);
    CHECK(term.cursorRow() == 1 && term.cursorCol() == 4);
    term.feed("\x1b[2J\x1b[H");  // clear, home
    CHECK(term.cell(1, 0).ch == 0 && term.cursorRow() == 0);
    term.feed("\xc3\xa7\xe4\xb8\xad");  // ç, then a wide character
    CHECK(term.cell(0, 0).ch == 0xE7 && term.cell(0, 1).ch == 0x4E2D && term.cell(0, 1).width == 2);
    // Keys become the bytes a terminal sends.
    term.key(term::Key::Up);
    term.text('c', true);
    CHECK(term.takeOutput() == "\x1b[A\x03");
    term.resize(10, 40);
    CHECK(term.rows() == 10 && term.cols() == 40);
}

static void testGames() {
    using namespace games;
    const auto& nrst = MultiTap::letters(MultiTap::LetterLayout::Nrst);
    const auto& abc = MultiTap::letters(MultiTap::LetterLayout::Abc);
    // Hidden word: places first, then elsewhere, no more often than the letter occurs.
    CHECK(feedback("apple", "apple") == "ggggg");
    CHECK(feedback("apple", "paper") == "yygy.");
    CHECK(feedback("abbey", "babes") == "yygg.");
    CHECK(feedback("hello", "lllll") == "..gg.");
    CHECK(feedback("hello", "olleh") == "yygyy");
    // Presses and pairs.
    CHECK(buttonOf(nrst, 'e') == South && pressesOf(nrst, 'y') == 3 && pressesOf(abc, 's') == 4);
    CHECK(lettersOn(nrst, South | DDown, 0) == "egmtuy");
    CHECK(lettersOn(nrst, South | DDown, 1) == "et");
    CHECK(lettersOn(abc, DLeft, 3) == "pqr");
    CHECK(onlyFrom("tree", "ter") && !onlyFrom("tree", "te") && !onlyFrom("", "abc"));
    // Lanes: a letter is its button pressed as many times as it takes.
    const std::vector<Btn> n = notesFor(abc, "cab");
    CHECK(n.size() == 6 && std::all_of(n.begin(), n.end(), [](Btn b) { return b == South; }));
    CHECK(notesFor(nrst, "to") == (std::vector<Btn>{DDown, West}));
    // Spellbook: the first letter's button, presses plus length, echoes halve.
    CHECK(spellRune(abc, "moss") == DDown && spellRune(nrst, "moss") == DDown && spellRune(abc, "") == (Btn)0);
    CHECK(spellPower(abc, "cab") == 6 && spellPower(abc, "moss") == 1 + 3 + 4 + 4 + 1);
    CHECK(spellDamage(10, 2, 0) == 20 && spellDamage(10, 1, 1) == 5 && spellDamage(10, 0, 0) == 0);
    CHECK(spellDamage(3, 1, 5) == 1);
    Rng r(42);
    bool inRange = true;
    for (int i = 0; i < 1000; ++i) inRange = inRange && r.below(7) < 7;
    CHECK(inRange);
}

static void testIrcMessages() {
    irc::Message m;
    CHECK(irc::parse("@time=2026-12-13T17:12:25.123Z;msgid=a\\sb :nick!u@h PRIVMSG #chan :hello there", m));
    CHECK(m.command == "PRIVMSG" && m.source == "nick!u@h" && m.nick() == "nick");
    CHECK(m.params.size() == 2 && m.param(0) == "#chan" && m.param(1) == "hello there");
    CHECK(m.tag("msgid") == "a b" && m.tag("time") == "2026-12-13T17:12:25.123Z");
    CHECK(irc::parse("ping :x", m) && m.command == "PING" && m.param(0) == "x");
    CHECK(irc::parse(":srv 005 me CHANTYPES=# :are supported", m) && m.params.size() == 3);
    CHECK(!irc::parse("", m));
    CHECK(irc::line({"PRIVMSG", "#a", "hi there"}) == "PRIVMSG #a :hi there");
    CHECK(irc::line({"JOIN", "#a"}) == "JOIN #a");
    CHECK(irc::line({"PRIVMSG", "#a", ":)"}) == "PRIVMSG #a ::)");
    CHECK(irc::line({"PRIVMSG", "#a", ""}) == "PRIVMSG #a :");
    CHECK(irc::unescapeTag(irc::escapeTag("a; b\\c")) == "a; b\\c");
    CHECK(irc::fold("Nick[A]") == "nick{a}" && irc::fold("Nick[A]", "ascii") == "nick[a]");
    CHECK(irc::stripFormatting("\x02" "bold\x02 \x03" "04,12red\x03 \x1Dit") == "bold red it");
    std::string cmd, rest;
    CHECK(irc::ctcp("\x01" "ACTION waves\x01", cmd, rest) && cmd == "ACTION" && rest == "waves");
    const long long t = irc::parseTime("2026-12-13T17:12:25.123Z");
    CHECK(t == 1797181945123LL);
    CHECK(irc::formatTime(t) == "2026-12-13T17:12:25.123Z");
    CHECK(irc::parseTime("2026-12-13T17:12:25Z") == 1797181945000LL);
    CHECK(irc::base64("test\0test\0testpass" + std::string()) == "dGVzdA==");
    CHECK(irc::saslPlain("test", "testpass") == std::vector<std::string>{"dGVzdAB0ZXN0AHRlc3RwYXNz"});
}

// Lines in, lines out: a soju login, a bound network, history and markers.
static void testIrcClient() {
    auto drain = [](irc::Client& c) { return c.takeOut(); };
    auto has = [](const std::vector<std::string>& v, const std::string& s) {
        return std::find(v.begin(), v.end(), s) != v.end();
    };
    irc::Config cfg;
    cfg.nick = cfg.user = "test";
    cfg.password = "testpass";
    cfg.bind = "1";
    cfg.serverName = "alpha";  // the bouncer's name for the network
    irc::Client c(cfg);
    c.setNow(1797181945000LL);
    c.start();
    auto out = drain(c);
    CHECK(out.size() == 3 && out[0] == "CAP LS 302" && out[1] == "NICK test");
    c.handle(":srv CAP * LS * :sasl=PLAIN server-time batch");
    CHECK(drain(c).empty());  // more to come
    c.handle(":srv CAP * LS :soju.im/bouncer-networks draft/chathistory draft/read-marker echo-message message-tags");
    out = drain(c);
    CHECK(out.size() == 1 && out[0].rfind("CAP REQ :sasl server-time message-tags batch", 0) == 0);
    c.handle(":srv CAP * ACK :sasl server-time batch message-tags echo-message draft/chathistory draft/read-marker soju.im/bouncer-networks");
    CHECK(drain(c) == std::vector<std::string>{"AUTHENTICATE PLAIN"});
    c.handle("AUTHENTICATE +");
    CHECK(drain(c) == std::vector<std::string>{"AUTHENTICATE dGVzdAB0ZXN0AHRlc3RwYXNz"});
    c.handle(":srv 903 test :SASL authentication successful");
    out = drain(c);
    CHECK(out == (std::vector<std::string>{"BOUNCER BIND 1", "CAP END"}));
    c.handle(":srv 001 test :Welcome");
    c.handle(":srv 005 test CASEMAPPING=ascii CHANTYPES=# NETWORK=Upstream PREFIX=(ov)@+ :are supported");
    CHECK(c.registered() && c.networkName() == "alpha");
    out = drain(c);
    CHECK(out.size() == 1 && out[0].rfind("CHATHISTORY TARGETS", 0) == 0);

    // Joining: the buffer, its names, the history and the read marker.
    c.handle("@time=2026-12-13T16:59:00.000Z :test!u@h JOIN #chan");
    CHECK(has(drain(c), "CHATHISTORY LATEST #chan * 100"));
    c.handle(":srv 353 test = #chan :@test +bob alice");
    c.handle(":srv 366 test #chan :End");
    const int ch = c.find("#chan");
    CHECK(ch == 1 && c.buffers()[ch].members.size() == 3 && c.buffers()[ch].members["bob"].prefix == "+");
    c.handle("BATCH +h chathistory #chan");
    c.handle("@batch=h;time=2026-12-13T17:00:00.000Z;msgid=1 :bob!u@h PRIVMSG #chan :old one");
    c.handle("@batch=h;time=2026-12-13T17:01:00.000Z;msgid=2 :alice!u@h PRIVMSG #chan :test: hi");
    c.handle("BATCH -h");
    c.handle("MARKREAD #chan timestamp=2026-12-13T17:00:30.000Z");
    const irc::Buffer& b = c.buffers()[ch];
    CHECK(b.lines.size() == 3);  // joined, and the two
    CHECK(b.unread == 1 && b.highlight);
    // The same message live again is dropped.
    c.handle("@time=2026-12-13T17:01:00.000Z;msgid=2 :alice!u@h PRIVMSG #chan :test: hi");
    CHECK(c.buffers()[ch].lines.size() == 3);
    c.markRead(ch);
    CHECK(has(drain(c), "MARKREAD #chan timestamp=2026-12-13T17:01:00.000Z"));
    CHECK(c.buffers()[ch].unread == 0);

    // A private message opens a conversation (and asks for its history).
    c.handle("@time=2026-12-13T17:02:00.000Z :bob!u@h PRIVMSG test :psst");
    const int q = c.find("bob");
    CHECK(q > ch && c.buffers()[q].kind == irc::Buffer::Query && c.buffers()[q].unread == 1);
    CHECK(has(drain(c), "CHATHISTORY LATEST bob * 100"));
    // Sending: with echo-message nothing is added until it comes back.
    c.say(q, "hello");
    CHECK(drain(c) == std::vector<std::string>{"PRIVMSG bob hello"});
    CHECK(c.buffers()[q].lines.size() == 1);
    c.handle(":test!u@h PRIVMSG bob hello");
    CHECK(c.buffers()[q].lines.size() == 2 && c.buffers()[q].lines.back().self);
    c.action(ch, "waves");
    CHECK(drain(c) == std::vector<std::string>{"PRIVMSG #chan :\x01" "ACTION waves\x01"});

    // Nicks, modes and leaving.
    c.handle(":srv MODE #chan +o bob");
    CHECK(c.buffers()[ch].members["bob"].prefix == "@+");
    c.handle(":bob!u@h NICK robert");
    CHECK(c.find("robert") == q && c.buffers()[ch].members.count("robert"));
    CHECK(c.complete(ch, "ro") == std::vector<std::string>{"robert"});
    c.handle(":alice!u@h QUIT :bye");
    CHECK(!c.buffers()[ch].members.count("alice"));
    c.handle("PING :abc");
    CHECK(drain(c) == std::vector<std::string>{"PONG abc"});
    c.close(ch);
    CHECK(drain(c) == std::vector<std::string>{"PART #chan"} && c.find("#chan") < 0);

    // The bouncer's own connection lists the networks.
    irc::Config bc = cfg;
    bc.bind.clear();
    irc::Client bouncer(bc);
    bouncer.start();
    bouncer.handle(":srv CAP * LS :soju.im/bouncer-networks soju.im/bouncer-networks-notify batch");
    bouncer.handle(":srv CAP * ACK :soju.im/bouncer-networks soju.im/bouncer-networks-notify batch");
    out = drain(bouncer);
    CHECK(out.back() == "CAP END" && has(out, "PASS testpass"));
    bouncer.handle(":srv 001 test :Welcome");
    bouncer.handle("BATCH +1 soju.im/bouncer-networks");
    bouncer.handle("@batch=1 BOUNCER NETWORK 1 name=alpha;state=connected");
    bouncer.handle("@batch=1 BOUNCER NETWORK 2 name=beta\\sx;state=connecting");
    bouncer.handle("BATCH -1");
    CHECK(bouncer.networksChanged() && !bouncer.networksChanged());
    CHECK(bouncer.networks().size() == 2 && bouncer.networks()[1].name == "beta x");
    bouncer.handle("BOUNCER NETWORK 2 state=connected");
    CHECK(bouncer.networks()[1].state == "connected" && bouncer.networks()[1].name == "beta x");
    bouncer.handle("BOUNCER NETWORK 1 *");
    CHECK(bouncer.networks().size() == 1 && bouncer.networks()[0].id == "2");
}

// A ZIP archive of the files given; `deflated` packs them.
static std::string makeZip(const std::vector<std::pair<std::string, std::string>>& files, bool deflated) {
    std::string out, dir;
    auto le = [](std::string& s, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) s += (char)(v >> (8 * i));
    };
    for (const auto& [name, data] : files) {
        std::string packed = data;
        if (deflated) {
            packed.assign(compressBound(data.size()) + 16, '\0');
            z_stream z{};
            deflateInit2(&z, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
            z.next_in = (Bytef*)data.data();
            z.avail_in = (uInt)data.size();
            z.next_out = (Bytef*)packed.data();
            z.avail_out = (uInt)packed.size();
            deflate(&z, Z_FINISH);
            packed.resize(z.total_out);
            deflateEnd(&z);
        }
        std::string common;  // the fields both headers share
        le(common, 20, 2), le(common, 0, 2), le(common, deflated ? 8 : 0, 2), le(common, 0, 4);
        le(common, (uint32_t)crc32(0, (const Bytef*)data.data(), (uInt)data.size()), 4);
        le(common, (uint32_t)packed.size(), 4), le(common, (uint32_t)data.size(), 4);
        le(common, (uint32_t)name.size(), 2), le(common, 0, 2);
        le(dir, 0x02014b50, 4), le(dir, 20, 2);
        dir += common;
        le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 2), le(dir, 0, 4), le(dir, (uint32_t)out.size(), 4);
        dir += name;
        le(out, 0x04034b50, 4);
        out += common + name + packed;
    }
    const uint32_t at = (uint32_t)out.size();
    out += dir;
    le(out, 0x06054b50, 4), le(out, 0, 4), le(out, (uint32_t)files.size(), 2), le(out, (uint32_t)files.size(), 2);
    le(out, (uint32_t)dir.size(), 4), le(out, at, 4), le(out, 0, 2);
    return out;
}

static void testGempub() {
    using gem::Gempub;
    using gem::Url;
    CHECK(Gempub::isBookName("a.gpub") && Gempub::isBookName("Star Maker.GPUB") && !Gempub::isBookName(".gpub"));
    CHECK(!Gempub::isBookName("a.epub"));

    const std::vector<std::pair<std::string, std::string>> files = {
        {"metadata.txt", "\xEF\xBB\xBFtitle: Star Maker: a novel \r\nauthor:Olaf Stapledon\r\ngpubVersion: 1.0.0\r\n"
                         "index: ./book/index.gmi\r\ncover: cover.jpg\r\n"},
        {"cover.jpg", "jpg"},
        {"book/index.gmi", "# Contents\n=> ch1.gmi One\n=> gemini://example.org/ Out\n=> https://example.org/\n"
                           "=> ./my%20ch2.gmi Two\n=> ch1.gmi One again\n=> gone.gmi Missing\n=> index.gmi Here\n"
                           "=> /book/images/a.png Map\n=> /ch3.gmi Three\n=> part/ Part\n"},
        {"book/ch1.gmi", std::string(5000, 'x')},
        {"book/my ch2.gmi", "two"},
        {"book/ch3.gmi", ""},
        {"book/images/a.png", "png"},
        {"book/part/index.gmi", "part"},
    };
    for (bool deflated : {false, true}) {
        std::string error, text;
        const std::string zip = makeZip(files, deflated);
        const auto book = Gempub::open(zip, error);
        CHECK(book != nullptr);
        if (!book) return;
        CHECK(book->title() == "Star Maker: a novel" && book->meta("author") == "Olaf Stapledon");
        CHECK(book->indexUrl() == "gpub:///book/index.gmi");
        const std::vector<std::string> order = {"gpub:///book/ch1.gmi", "gpub:///book/my%20ch2.gmi", "gpub:///book/images/a.png",
                                                "gpub:///book/ch3.gmi", "gpub:///book/part/index.gmi"};
        CHECK(book->order() == order);
        CHECK(book->fileFor(Url::parse(order[1])) == "book/my ch2.gmi");
        CHECK(book->fileFor(Url::parse(order[0]).resolve("../cover.jpg")) == "cover.jpg");
        CHECK(book->fileFor(Url::parse("gpub:///nope.gmi")).empty());
        CHECK(book->fileFor(Url::parse("gemini://h/cover.jpg")).empty());
        CHECK(book->read("book/ch1.gmi", text, error) && text == files[3].second);
        CHECK(book->read("book/ch3.gmi", text, error) && text.empty());
        CHECK(!book->read("nope", text, error) && !error.empty());
        const std::string about = book->aboutPage();
        CHECK(about.find("* Author: Olaf Stapledon\n") != std::string::npos);
        CHECK(about.find("=> /cover.jpg Cover\n") != std::string::npos);
        // Cut short or altered anywhere: refused or read, never a crash.
        for (size_t n = 0; n < zip.size(); n += 7) Gempub::open(zip.substr(0, n), error);
        for (size_t i = 0; i < zip.size(); ++i) {
            std::string bad = zip;
            bad[i] = (char)~bad[i];
            if (const auto b = Gempub::open(bad, error))
                for (const std::string& u : b->order()) b->read(b->fileFor(Url::parse(u)), text, error);
        }
    }

    std::string error;
    CHECK(!Gempub::open("not a zip archive, only some text", error) && !error.empty());
    CHECK(!Gempub::open(makeZip({{"a.gmi", "hi"}}, false), error) && error.find("index") != std::string::npos);
    // No metadata, or metadata naming an index that isn't there: the root's.
    auto plain = Gempub::open(makeZip({{"index.gmi", "=> a.gmi\n"}, {"a.gmi", "hi"}}, true), error);
    CHECK(plain && plain->title().empty() && plain->order().size() == 1);
    plain = Gempub::open(makeZip({{"metadata.txt", "title: T\nindex: x/y.gmi"}, {"index.gmi", ""}}, true), error);
    CHECK(plain && plain->indexUrl() == "gpub:///index.gmi" && plain->title() == "T");
}

int main() {
    testBuffer();
    testSsh();
    testTracker();
    testMultiTap();
    testHoldUppercase();
    testPadLayout();
    testLetterSettings();
    testTutor();
    testFall();
    testGames();
    testQr();
    testUndo();
    testTextInput();
    testDeleteLastLine();
    testCursorMoves();
    testEditingAtCursor();
    testLayout();
    testUrl();
    testGemtext();
    testBookmarks();
    testGempub();
    testAnsi();
    testFileHelpers();
    testReplaceFile();
    testLocalFiles();
    testTermColors();
    testMarkdown();
    testHighlighters();
    testImages();
    testIdentities();
    testNetload();
    testRadioParsing();
    testWeather();
    testIrcMessages();
    testIrcClient();
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
