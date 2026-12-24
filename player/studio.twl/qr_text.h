// What the text of a code is: a web address, a Wi-Fi network, a contact, an
// address to call or write to, a place, a date. Everything else stays text.
#ifndef STUDIO_QR_TEXT_H
#define STUDIO_QR_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { SAID_TEXT, SAID_LINK, SAID_WIFI, SAID_CONTACT, SAID_PHONE, SAID_MAIL, SAID_MESSAGE, SAID_PLACE, SAID_EVENT, SAID_KINDS };
enum { WIFI_OPEN, WIFI_WEP, WIFI_WPA, WIFI_OTHER };
// The labels of the lines, in the order of the names the caller gives.
enum { LINE_NAME, LINE_PHONE, LINE_MAIL, LINE_ADDRESS, LINE_LINK, LINE_COMPANY, LINE_JOB, LINE_BIRTHDAY, LINE_NOTE, LINE_FROM, LINE_TO, LINE_PLACE,
       LINE_SUBJECT, LINE_MESSAGE, LINES };

typedef struct {
    uint8_t kind, safety;
    bool hidden;                // a network that does not tell its name
    char name[100];             // the network; or the server of a link
    char secret[100];           // the network's password
    char sheet[2600];           // the readable form, "label: value" in lines; empty for text, links and networks
    size_t size;                // of the sheet
    char work[700];
} said_t;

// text: UTF-8, n bytes. What does not fit into a field is left out.
void said_read(said_t *s, const char *text, size_t n, const char *const labels[LINES]);

#endif
