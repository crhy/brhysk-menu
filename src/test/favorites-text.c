/*
 * This file is part of brisk-menu.
 *
 * Copyright © 2026 rhY Thornton and Spaced Linux contributors
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 */

#define _GNU_SOURCE

#include <config.h>

#include <glib.h>
#include <glib/gi18n.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

struct lang_check {
        const char *lang;
        const char *favorites;
        const char *pin;
        const char *unpin;
};

static const struct lang_check checks[] = {
        { "de",    "Favoriten",  "Zu Favoriten hinzufügen", "Aus Favoriten entfernen" },
        { "en_US", "Favorites",  "Pin to favorites menu",   "Unpin from favorites menu" },
        { "en_GB", "Favourites", "Pin to favourites menu",  "Unpin from favourites menu" },
};

/* gettext caches the catalog per process, so each language is checked in its
 * own forked child with LANGUAGE set before the domain is bound. glibc only
 * loads a catalog once setlocale() has run, as every real start of the menu
 * does. */
static int check_one(const struct lang_check *c, const char *mo_dir)
{
        setenv("LANGUAGE", c->lang, TRUE);
        setlocale(LC_ALL, "");
        bindtextdomain(GETTEXT_PACKAGE, mo_dir);
        textdomain(GETTEXT_PACKAGE);

        struct {
                const char *msgid;
                const char *expect;
        } items[] = {
                { "Favorites", c->favorites },
                { "Pin to favorites menu", c->pin },
                { "Unpin from favorites menu", c->unpin },
        };

        int bad = 0;
        for (guint i = 0; i < G_N_ELEMENTS(items); i++) {
                const char *got = dgettext(GETTEXT_PACKAGE, items[i].msgid);
                if (g_strcmp0(got, items[i].expect) != 0) {
                        fprintf(stderr,
                                "FAIL: LANGUAGE=%s: \"%s\" gave \"%s\", expected \"%s\"\n",
                                c->lang, items[i].msgid, got, items[i].expect);
                        bad = 1;
                }
        }
        return bad;
}

int main(int argc, char **argv)
{
        if (argc != 2) {
                fprintf(stderr, "usage: favorites-text <mo-dir>\n");
                return 1;
        }

        int failed = 0;
        for (guint i = 0; i < G_N_ELEMENTS(checks); i++) {
                pid_t pid = fork();
                if (pid < 0) {
                        fprintf(stderr, "FAIL: fork failed\n");
                        return 1;
                }
                if (pid == 0) {
                        _exit(check_one(&checks[i], argv[1]));
                }
                int status = 0;
                if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status) ||
                    WEXITSTATUS(status) != 0) {
                        failed = 1;
                }
        }

        if (failed == 0) {
                g_print("favorites-text: de, en_US and en_GB translate as expected\n");
        }
        return failed;
}