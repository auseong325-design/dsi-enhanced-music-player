// What a code's text is: made up examples, then nonsense.
#include <stdio.h>
#include <stdlib.h>
#include "../studio.twl/qr_text.c"

#define OK(c) do { if (!(c)) { printf("%s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)
static const char *const labels[LINES] = {"name", "phone", "mail", "address", "link", "company", "job", "birthday", "note", "from", "to", "place", "subject", "message"};
static said_t s;

static void is(const char *text, int kind, const char *sheet)
{
    said_read(&s, text, strlen(text), labels);
    if (s.kind != kind || strcmp(s.sheet, sheet)) { printf("[%s]\n is %d [%s]\n not %d [%s]\n", text, s.kind, s.sheet, kind, sheet); exit(1); }
}

static void net(const char *text, const char *name, const char *secret, int safety, bool hidden)
{
    is(text, SAID_WIFI, "");
    if (strcmp(s.name, name) || strcmp(s.secret, secret) || s.safety != safety || s.hidden != hidden)
    { printf("[%s]: [%s] [%s] %d %d\n", text, s.name, s.secret, s.safety, s.hidden); exit(1); }
}

int main(void)
{
    is("Just words; and: marks", SAID_TEXT, "");
    is("", SAID_TEXT, "");
    is("https://example.com/a?b=c", SAID_LINK, ""); OK(!strcmp(s.name, "example.com"));
    is("HTTPS://bank.example@evil.example:8080/x", SAID_LINK, ""); OK(!strcmp(s.name, "evil.example:8080"));
    is("https:///", SAID_TEXT, "");
    is("http://one.example\nand more", SAID_TEXT, "");
    net("WIFI:T:WPA;S:Attic;P:paper boats;;", "Attic", "paper boats", WIFI_WPA, false);
    net("WIFI:S:a\\;b\\:c\\\\d;P:\\\"x\\,y;T:WPA2;H:true;;", "a;b:c\\d", "\"x,y", WIFI_WPA, true);
    net("wifi:t:nopass;s:카페 창가;;", "카페 창가", "", WIFI_OPEN, false);
    net("WIFI:S:\"beef\";P:\"cafe\";T:WEP;;", "beef", "cafe", WIFI_WEP, false);
    net("WIFI:S:x;P:y", "x", "y", WIFI_WPA, false);
    net("WIFI:T:WPA2-EAP;S:x;P:y;;", "x", "y", WIFI_OTHER, false);
    is("WIFI:T:WPA;P:lost;;", SAID_TEXT, "");
    is("MECARD:N:Moon,Ada;TEL:0105550123;EMAIL:ada@example.com;ADR:,,1 Shore Rd,Bay,,,;;", SAID_CONTACT,
       "name: Ada Moon\nphone: 0105550123\nmail: ada@example.com\naddress: 1 Shore Rd, Bay");
    is("MECARD:N:김,하늘;TEL:010-555-0123;BDAY:20011224;NOTE:비 오는 날\\; 우산;;", SAID_CONTACT, "name: 김하늘\nphone: 010-555-0123\nbirthday: 2001-12-24\nnote: 비 오는 날; 우산");
    is("BEGIN:VCARD\r\nVERSION:3.0\r\nN:Moon;Ada;;;\r\nTEL;TYPE=CELL:+82 10 555 0123\r\nADR;TYPE=HOME:;;1 Shore Rd;Bay;;12345;\r\nORG:Paper;Boats\r\n"
       "NOTE:two\\nlines and a fol\r\n ded one\r\nFN:Ada L. Moon\r\nitem1.EMAIL:ada@example.com\r\nEND:VCARD\r\n", SAID_CONTACT,
       "name: Ada L. Moon\nphone: +82 10 555 0123\naddress: 1 Shore Rd, Bay, 12345\ncompany: Paper Boats\nnote: two\nlines and a folded one\nmail: ada@example.com");
    is("BEGIN:VCARD\nVERSION:2.1\nN;CHARSET=UTF-8;ENCODING=QUOTED-PRINTABLE:=EA=B9=80;=ED=95=98=\n=EB=8A=98;;;\nTEL:123\nEND:VCARD", SAID_CONTACT, "name: 김하늘\nphone: 123");
    is("BEGIN:VCARD\nTEL;VALUE=uri:tel:+82-10\nEND:VCARD", SAID_CONTACT, "phone: +82-10");
    is("BEGIN:VCARD\nEND:VCARD", SAID_TEXT, "");
    is("BEGIN:VCALENDAR\nBEGIN:VEVENT\nDTSTART:20261224T193000\nDTEND:20261224T210000Z\nSUMMARY:Last train\nLOCATION:Platform 2\nEND:VEVENT\nEND:VCALENDAR", SAID_EVENT,
       "subject: Last train\nfrom: 2026-12-24 19:30\nto: 2026-12-24 21:00 UTC\nplace: Platform 2");
    is("tel:+82105550123", SAID_PHONE, "phone: +82105550123");
    is("mailto:ada@example.com?subject=%EC%95%88%EB%85%95&body=a%20b", SAID_MAIL, "mail: ada@example.com\nsubject: 안녕\nmessage: a b");
    is("MATMSG:TO:ada@example.com;SUB:hi;BODY:there;;", SAID_MAIL, "mail: ada@example.com\nsubject: hi\nmessage: there");
    is("SMSTO:0105550123:see you: soon", SAID_MESSAGE, "phone: 0105550123\nmessage: see you: soon");
    is("sms:0105550123?body=see%20you", SAID_MESSAGE, "phone: 0105550123\nmessage: see you");
    is("geo:37.5,127.0?q=The+pier", SAID_PLACE, "place: The+pier\naddress: 37.5,127.0");

    static const char *const seeds[] = {"WIFI:T:WPA;S:a;P:b;;", "MECARD:N:김,b;TEL:1;ADR:,,x;;", "BEGIN:VCARD\r\nN;ENCODING=QUOTED-PRINTABLE:=EA=B9;x;\r\nADR:;;a;b\r\nFN:\\n\\;x\r\n",
        "mailto:a?subject=%EC%95&body=%0", "geo:1,2?q=%", "smsto:1:2", "https://a@b/c", "BEGIN:VEVENT\nDTSTART:20261224T1\nDTEND:20261224TZ\nSUMMARY:x"};
    srand(5);
    int kinds[SAID_KINDS] = {0};
    for (int i = 0; i < 300000; i++)
    {
        const char *seed = seeds[i % 8];
        size_t n = strlen(seed), room = rand() % 50 ? n + rand() % 20 : 3000 + rand() % 6000;
        char *t = malloc(room);         // exactly as long as it says: the sanitizer sees a step beyond
        for (size_t k = 0; k < room; k++) t[k] = k < n ? seed[k] : room > 3000 ? "a:;=\\ \n%"[rand() % (rand() % 9 ? 1 : 8)] : ";:=\\\n\r %,\"A\xea"[rand() % 12];
        for (int k = rand() % 4; k > 0; k--) t[rand() % room] = rand() % 3 ? ";:=\\\n\r %,?&"[rand() % 11] : (char)rand();
        said_read(&s, t, room, labels);
        OK(s.kind < SAID_KINDS && s.size < sizeof(s.sheet) && strlen(s.sheet) == s.size && strlen(s.name) < sizeof(s.name) && strlen(s.secret) < sizeof(s.secret));
        for (const char *p = s.sheet; *p; ) { const int l = letter(p, s.sheet + s.size); OK(l && ((uint8_t)*p >= ' ' || *p == '\n')); p += l; }
        kinds[s.kind]++;
        free(t);
    }
    printf("qr_text: passed; nonsense was text %d, link %d, network %d, contact %d, mail %d, message %d, place %d, event %d\n", kinds[0], kinds[1], kinds[2], kinds[3], kinds[5], kinds[6], kinds[7], kinds[8]);
    return 0;
}
