/* The phones paired over Bluetooth (bt_stack.c), for the Phones page. */
#ifndef BT_PHONES_H
#define BT_PHONES_H

#ifdef __cplusplus
extern "C" {
#endif

#define BT_PHONE_NAME 80   /* a line of bt_bonds.txt with it fits the 160 bytes older versions read */

/* One known phone, for the Phones page. */
struct bt_phone {
    char mac[18];
    char name[BT_PHONE_NAME]; /* UTF-8, for a page through bt_name_show(); "" until it has connected once */
    int main;                 /* called first */
    int used;                 /* has run CarPlay here */
    int here;                 /* connected now */
};

/* The Phones page, with or without a running stack; state_dir is the stack's. From any thread. */
int bt_phones_list(const char *state_dir, struct bt_phone *out, int max); /* in calling order; returns how many there are */
int bt_phones_set_main(const char *state_dir, const char *mac, int on);
int bt_phones_remove(const char *state_dir, const char *mac); /* the phone must pair again */
/* Calls this phone first, once; NULL: calls nobody and keeps the known phones out until a new phone has paired, for two
 * minutes at most. Applies to the running stack, else to the next one if it starts within a minute. -1 while a phone is
 * connected. */
int bt_phones_ask(const char *mac);

/* Pairing with a code (numeric comparison): the phone and the screen show the same 6 digits, the user confirms both.
 * on: a screen can show the code and ask Yes/No; until then a phone pairs without a code (Just Works). With it on, a
 * device that cannot show a code is refused. A phone paired before without a code keeps its key: refused, an iPhone
 * that still holds a key for the car does not pair again until the car is forgotten on it. */
void bt_phones_pairing_ui(int on);
/* A code waiting for Yes/No: returns its request number (a new number is a new pairing), the code ("123456") and the
 * phone's name (UTF-8, "" until known); 0 when none waits. From any thread. */
int bt_phones_pairing(char code[7], char name[BT_PHONE_NAME]);
/* The user's answer to that request; the Bluetooth thread sends it within 200 ms. Without an answer the pairing is
 * refused after 30 s. -1: that request is gone (answered, timed out, the phone left). From any thread. */
int bt_phones_confirm(int request, int yes);

#ifdef __cplusplus
}
#endif

#endif
