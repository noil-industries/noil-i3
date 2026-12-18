// Narrow adapters to the Linux PAM conversation and XKB C interfaces.
#include <security/pam_appl.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
#include <string.h>
#include <xkbcommon/xkbcommon-x11.h>
#include <xcb/xcb.h>

struct login {
    const char *user;
    const char *secret;
    int answered;
};

static int converse(int n, const struct pam_message **msg,
                    struct pam_response **out, void *data) {
    struct login *login = data;
    if (n < 1 || n > PAM_MAX_NUM_MSG || !msg || !out)
        return PAM_CONV_ERR;
    struct pam_response *r = calloc(n, sizeof(*r));
    if (!r) return PAM_BUF_ERR;
    for (int i = 0; i < n; ++i) {
        if (!msg[i]) goto error;
        switch (msg[i]->msg_style) {
        case PAM_PROMPT_ECHO_OFF:
            // Never replay a password as a second factor.
            if (login->answered++) goto error;
            r[i].resp = strdup(login->secret);
            break;
        case PAM_PROMPT_ECHO_ON:
            r[i].resp = strdup(login->user);
            break;
        case PAM_TEXT_INFO:
        case PAM_ERROR_MSG:
            continue;
        default:
            goto error;
        }
        if (!r[i].resp) goto error;
    }
    *out = r; // PAM owns the successful response array.
    return PAM_SUCCESS;
error:
    for (int i = 0; i < n; ++i) {
        if (r[i].resp) explicit_bzero(r[i].resp, strlen(r[i].resp));
        free(r[i].resp);
    }
    free(r);
    return PAM_CONV_ERR;
}

int verify_user(const char *user, const char *secret) {
    struct login login = {user, secret, 0};
    struct pam_conv conv = {converse, &login};
    pam_handle_t *handle = NULL;
    struct stat st;
    const char *service = "noili3-lock";
    if (lstat("/etc/pam.d/noili3-lock", &st) < 0 && errno == ENOENT)
        service = "system-auth";
    int rc = pam_start(service, user, &conv, &handle);
    if (rc != PAM_SUCCESS) return 0;
    rc = pam_authenticate(handle, PAM_DISALLOW_NULL_AUTHTOK);
    if (rc == PAM_SUCCESS) rc = pam_acct_mgmt(handle, 0);
    const void *actual = NULL;
    int ok = rc == PAM_SUCCESS &&
        pam_get_item(handle, PAM_USER, &actual) == PAM_SUCCESS &&
        actual && !strcmp(actual, user);
    return pam_end(handle, rc) == PAM_SUCCESS && ok;
}

// The guard is single-threaded. Replace both objects together on remapping.
static struct xkb_state *state;
static struct xkb_keymap *map;

int reload_keyboard(void) {
    xcb_connection_t *c = xcb_connect(NULL, NULL);
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    struct xkb_keymap *next = NULL;
    if (ctx && !xcb_connection_has_error(c) &&
        xkb_x11_setup_xkb_extension(c, 1, 0, 0, NULL, NULL, NULL, NULL)) {
        int dev = xkb_x11_get_core_keyboard_device_id(c);
        if (dev >= 0) next = xkb_x11_keymap_new_from_device(ctx, c, dev, 0);
    }
    xkb_context_unref(ctx);
    xcb_disconnect(c);
    struct xkb_state *s = next ? xkb_state_new(next) : NULL;
    if (!s) {
        xkb_keymap_unref(next);
        return 0;
    }
    xkb_state_unref(state);
    xkb_keymap_unref(map);
    state = s;
    map = next;
    return 1;
}

unsigned translate_key(unsigned code, unsigned mods, char *out, size_t size) {
    xkb_state_update_mask(state, mods & 255, 0, 0, 0, 0, (mods >> 13) & 3);
    xkb_state_key_get_utf8(state, code, out, size);
    return xkb_state_key_get_one_sym(state, code);
}

const char *layout_name(unsigned mods) {
    return xkb_keymap_layout_get_name(map, (mods >> 13) & 3);
}
