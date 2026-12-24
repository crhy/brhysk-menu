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

#pragma once

BRISK_BEGIN_PEDANTIC
#include <glib.h>
BRISK_END_PEDANTIC

/**
 * The application actions Brhysk Menu performs itself, with no helper.
 */
typedef enum {
        BRISK_APP_ACTION_PROPERTIES = 0,
        BRISK_APP_ACTION_CHANGE_ICON,
        BRISK_APP_ACTION_UNINSTALL,
        BRISK_APP_ACTION_CHECK_UPDATES,
        BRISK_APP_ACTION_RESTORE_ICON,
} BriskAppAction;

/**
 * Package systems we know how to talk to, in lookup order.
 */
typedef enum {
        BRISK_PKG_APT = 0,
        BRISK_PKG_RPM_DNF,
        BRISK_PKG_RPM_ZYPPER,
        BRISK_PKG_PACMAN,
        BRISK_PKG_EOPKG,
        BRISK_PKG_SYSTEM_COUNT,
} BriskPkgSystem;

/**
 * Who owns the installed application behind a desktop file.
 */
typedef enum {
        BRISK_APP_OWNER_NONE = 0,
        BRISK_APP_OWNER_FLATPAK,
        BRISK_APP_OWNER_PACKAGE,
} BriskAppOwnerKind;

typedef struct {
        BriskAppOwnerKind kind;
        gchar *id;        /* Flatpak ID or package name */
        gchar *scope;     /* "user" or "system" for Flatpak, NULL otherwise */
        BriskPkgSystem system;
} BriskAppOwner;

typedef struct {
        gchar *override_path;
        gchar *icon_path;
} BriskIconOverride;

void brisk_app_owner_free(BriskAppOwner *owner);
void brisk_app_icon_override_free(BriskIconOverride *override);

/**
 * Desktop file ID for an override: subdirectories are kept as dashes, so
 * /usr/share/applications/kde/foo.desktop becomes kde-foo.
 */
gchar *brisk_app_actions_desktop_id(const gchar *desktop_file);

/**
 * Find the Flatpak or package owner of a desktop file. Synchronous and quick:
 * only runs while a context menu is being built. Returns a BriskAppOwner,
 * freed with brisk_app_owner_free(), kind BRISK_APP_OWNER_NONE when nothing
 * owns the application.
 */
BriskAppOwner *brisk_app_actions_find_owner(const gchar *desktop_file);

/**
 * Does an override of ours exist for this desktop file?
 */
gboolean brisk_app_actions_has_custom_icon(const gchar *desktop_file);

/**
 * Perform the action for a desktop file. All work happens in GTK dialogs and
 * asynchronous subprocesses; nothing stays running after the menu is gone.
 */
void brisk_app_actions_run(BriskAppAction action, const gchar *desktop_file);

/* Testable pieces, no GTK and no real package managers involved */

/**
 * Package name out of an owner query's stdout, NULL when not owned.
 */
gchar *brisk_app_actions_parse_owner(BriskPkgSystem system, const gchar *output);

/**
 * Full removal argv, pkexec included where root is needed. Caller frees with
 * g_strfreev().
 */
gchar **brisk_app_actions_removal_argv(BriskAppOwnerKind kind, const gchar *id,
                                       const gchar *scope, BriskPkgSystem system);

/**
 * Full update-listing argv. Caller frees with g_strfreev().
 */
gchar **brisk_app_actions_updates_argv(BriskAppOwnerKind kind, const gchar *id,
                                       const gchar *scope, BriskPkgSystem system);

/**
 * Is the needle present in the output? Flatpak IDs and package names are
 * matched as whole words, so libfoo does not match libfoobar.
 */
gboolean brisk_app_actions_output_has(const gchar *output, const gchar *needle);

/**
 * Packages apt would remove alongside the target, from a simulation's
 * stdout. Caller frees with g_strfreev().
 */
gchar **brisk_app_actions_simulated_removals(const gchar *output, const gchar *pkg);

/**
 * Copy an image into the custom icon directory and write the desktop file
 * override with the new Icon. Existing keys, localised keys and Actions
 * groups survive. NULL on failure.
 */
BriskIconOverride *brisk_app_actions_write_icon_override(const gchar *desktop_file,
                                                         const gchar *image);