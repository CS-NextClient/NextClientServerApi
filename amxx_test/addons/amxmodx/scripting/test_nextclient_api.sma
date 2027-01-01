#include <amxmodx>
#include <amxmisc>
#include <fakemeta>
#include <reapi>

#include <next_client_api>

new LOG_FILE[] = "test_nextclient_api.log";

// Automated testing of natives where no human visual control is needed
// It is done in the ncl_client_api_ready() forward.
// #define AUTOTESTS

// Uncomment this if you do not want to check the values of the sandbox CVars yourself
#define AUTO_RESTORE_CVAR_VALUES

// ncl_precache_model() for default, already exists on client models like default weapon models
#define TEST_PRECACHE_AND_REPLACE_DEFAULT_MODELS

// ncl_precache_sound() for default, already exists on client sounds like steps
#define TEST_PRECACHE_AND_REPLACE_DEFAULT_SOUNDS

// Test of replace default hud.txt and HUD sprites
// ncl_upload_hudtxt() & ncl_precache_client_only()
#define TEST_PRECACHE_AND_REPLACE_HUD

// ncl_precache_model() for custom model
#define TEST_PRECACHE_AND_REPLACE_CUSTOM_MODELS

// ncl_precache_sound() for custom sound
#define TEST_PRECACHE_AND_REPLACE_CUSTOM_SOUNDS

// ncl_upload_file() for the material preset. Nothing else is needed at map start: a
// binding names the preset it comes from, and the client reads the file when it needs it.
#define TEST_WEAPON_MATERIALS

new const MAT_PRESET_FILE[] = "materials/test_nextclient/weapon_skins.mat";
new const MAT_TEST_WEAPON_NAME[] = "weapon_glock18";

// One per model: the stock glock and the test one under models/test_nextclient name their
// slide texture differently, and which of the two is drawn depends on whether the model
// replacement above is on.
new const MAT_TEST_MATERIALS[][] = { "golden_slide", "golden_slide_test_model" };

new const HUD_SPRITE_KILL[] = "sprites/test_nextclient/hud_sprites/kill.spr"
new const HUD_SPRITE_BLACK_HOLE[] = "sprites/test_nextclient/hud_sprites/ef_blackhole_loop.spr"

public plugin_init() {
    register_srvcmd("nc_radar", "cmd_nc_radar");
    register_plugin("Test NCL API", "1.7.0", "Nordic Warrior & Next21 Team");

    // Cmds for testing natives
    // look at next_client_api.inc
    register_concmd("ncl_is_client_api_ready",       "cmd_ncl_is_client_api_ready",      ADMIN_ALL);
    register_concmd("ncl_is_using_nextclient",       "cmd_ncl_is_using_nextclient",      ADMIN_ALL);
    register_concmd("ncl_get_nextclient_version",    "cmd_ncl_get_nextclient_version",   ADMIN_ALL);
    register_concmd("ncl_get_supported_features",    "cmd_ncl_get_supported_features",   ADMIN_ALL);
    register_concmd("ncl_test_sandbox_cvars",        "cmd_ncl_test_sandbox_cvars",       ADMIN_ALL);
    register_concmd("ncl_test_viewmodelfx_skin",     "cmd_ncl_test_viewmodelfx_skin",    ADMIN_ALL);
    register_concmd("ncl_test_viewmodelfx_body",     "cmd_ncl_test_viewmodelfx_body",    ADMIN_ALL);
    register_concmd("ncl_test_viewmodelfx_render",   "cmd_ncl_test_viewmodelfx_render",  ADMIN_ALL);
    register_concmd("ncl_restore_viewmodelfx",       "cmd_ncl_restore_viewmodelfx",      ADMIN_ALL);
    register_concmd("ncl_setfov",                    "cmd_ncl_setfov",                   ADMIN_ALL);
    register_concmd("ncl_invert_mouse",              "cmd_ncl_invert_mouse",             ADMIN_ALL);
    register_concmd("ncl_hudsprite_set",             "cmd_ncl_hudsprite_set",            ADMIN_ALL); // ncl_send_hud_sprite(), ncl_send_hud_sprite_full_screen()
    register_concmd("ncl_hudsprite_clear",           "cmd_ncl_hudsprite_clear",          ADMIN_ALL); // ncl_clear_hud_sprite()
    register_concmd("ncl_test_override_weapon_sound","cmd_ncl_test_override_weapon_sound",ADMIN_ALL); // ncl_override_weapon_sound()
    register_concmd("ncl_test_override_weapon_sound_clear","cmd_ncl_test_override_weapon_sound_clear",ADMIN_ALL); // ncl_override_weapon_sound_clear()
    register_concmd("ncl_test_mat_bind",             "cmd_ncl_test_mat_bind",            ADMIN_ALL); // ncl_mat_bind()
    register_concmd("ncl_test_mat_unbind",           "cmd_ncl_test_mat_unbind",          ADMIN_ALL); // ncl_mat_clear()
    register_concmd("ncl_test_mat_wear",             "cmd_ncl_test_mat_wear",            ADMIN_ALL, "[userid] <wear: 0.0 untouched, 1.0 fully worn>"); // ncl_mat_param_all()
    register_concmd("ncl_get_client_hwid",           "cmd_ncl_get_client_hwid",          ADMIN_ALL);
    register_concmd("ncl_is_hwid_received",           "cmd_ncl_is_hwid_received",         ADMIN_ALL);

    // Other cmds
    // For ncl_test_sandbox_cvars() if AUTO_RESTORE_CVAR_VALUES is disabled
    register_concmd("ncl_restore_cvars_values", "cmd_ncl_restore_cvars_values", ADMIN_ALL);
    // For testing HUD limit health
    register_concmd("ncl_add_health", "cmd_ncl_add_health", ADMIN_ALL);
}

/* <== FORWARDS ==> */

public ncl_client_api_ready(id) {
    new eNclUsing:using_state = ncl_is_using_nextclient(id);

    new hwid[NCL_HWID_LENGTH + 1];
    new bool:has_hwid = ncl_get_client_hwid(id, hwid, charsmax(hwid));

    log_to_file(LOG_FILE, "FORWARD <ncl_client_api_ready> called for player: %n (using=%d, hwid_received=%s, hwid=%s)",
        id, using_state, has_hwid ? "Yes" : "No", hwid);

    #if defined AUTOTESTS
    start_autotests(id);
    #endif

    return PLUGIN_HANDLED;
}

public ncl_hwid_received(id, const hwid[]) {
    log_to_file(LOG_FILE, "FORWARD <ncl_hwid_received> called for player: %n, hwid: %s", id, hwid);

    return PLUGIN_HANDLED;
}

/* <=== END FORWARDS ===> */

/* <== NATIVES ==> */

public cmd_ncl_is_client_api_ready(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_is_client_api_ready> testing called for player: %n", id);
    log_to_file(LOG_FILE, "Result: API ready? %s.", ncl_is_client_api_ready(id)  ? "Yes" : "No");
    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_is_using_nextclient(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_is_using_nextclient> testing called for player: %n", id);

    new result[32];
    new eNclUsing:is_using_next_client = ncl_is_using_nextclient(id);

    if (is_using_next_client == NCL_NOT_USING) { 
        result = "NCL_NOT_USING";
    } else if (is_using_next_client == NCL_DECLARE_USING) {
        result = "NCL_DECLARE_USING";
    } else if (is_using_next_client == NCL_USING_VERIFICATED) {
        result = "NCL_USING_VERIFICATED";
    } else {
        result = "UNEXPECTED RESULT"
    }

    log_to_file(LOG_FILE, "Result: %s", result);
    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_get_nextclient_version(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_get_nextclient_version> testing called for player: %n", id);

    new major_version, minor_version, patch_version;
    ncl_get_nextclient_version(id, major_version, minor_version, patch_version);

    log_to_file(LOG_FILE, "Result: NextClient version = %i.%i.%i", major_version, minor_version, patch_version);
    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_get_supported_features(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_get_supported_features> testing called for player: %n", id);

    new eFeaturesFlags:bitsum = ncl_get_supported_features(id);
    new result[512];

    if (bitsum & NCL_FEATURE_CVARS_SANDBOX) {
        add(result, charsmax(result), "NCL_FEATURE_CVARS_SANDBOX");
        bitsum &= ~NCL_FEATURE_CVARS_SANDBOX;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_VIEWMODEL_FX) {
        add(result, charsmax(result), "NCL_FEATURE_VIEWMODEL_FX");
        bitsum &= ~NCL_FEATURE_VIEWMODEL_FX;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_PRIVATE_PRECACHE) {
        add(result, charsmax(result), "NCL_FEATURE_PRIVATE_PRECACHE");
        bitsum &= ~NCL_FEATURE_PRIVATE_PRECACHE;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_VERIFICATION) {
        add(result, charsmax(result), "NCL_FEATURE_VERIFICATION");
        bitsum &= ~NCL_FEATURE_VERIFICATION;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_HUD_SPRITE) {
        add(result, charsmax(result), "NCL_FEATURE_HUD_SPRITE");
        bitsum &= ~NCL_FEATURE_HUD_SPRITE;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_HUD_SPRITE_RENDERMODE) {
        add(result, charsmax(result), "NCL_FEATURE_HUD_SPRITE_RENDERMODE");
        bitsum &= ~NCL_FEATURE_HUD_SPRITE_RENDERMODE;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_DEATHMSG_WPN_ICON) {
        add(result, charsmax(result), "NCL_FEATURE_DEATHMSG_WPN_ICON");
        bitsum &= ~NCL_FEATURE_DEATHMSG_WPN_ICON;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_WEAPON_SOUND_OVERRIDE) {
        add(result, charsmax(result), "NCL_FEATURE_WEAPON_SOUND_OVERRIDE");
        bitsum &= ~NCL_FEATURE_WEAPON_SOUND_OVERRIDE;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & FEATURE_INVERT_MOUSE) {
        add(result, charsmax(result), "FEATURE_INVERT_MOUSE");
        bitsum &= ~FEATURE_INVERT_MOUSE;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_MATERIALS_V1) {
        add(result, charsmax(result), "NCL_FEATURE_MATERIALS_V1");
        bitsum &= ~NCL_FEATURE_MATERIALS_V1;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_ADVANCED_RADAR_V1) {
        add(result, charsmax(result), "NCL_FEATURE_ADVANCED_RADAR_V1");
        bitsum &= ~NCL_FEATURE_ADVANCED_RADAR_V1;

        if (bitsum > any:0) {
            add(result, charsmax(result), " | ");
        }
    }

    if (bitsum & NCL_FEATURE_EXTENDED_AMMO) {
        add(result, charsmax(result), "NCL_FEATURE_EXTENDED_AMMO");
    }

    log_to_file(LOG_FILE, "Result: %s", result);
    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_get_client_hwid(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_get_client_hwid> testing called for player: %n", id);

    new hwid[NCL_HWID_LENGTH + 1];
    new bool:received = ncl_get_client_hwid(id, hwid, charsmax(hwid));

    log_to_file(LOG_FILE, "Result: received? %s, hwid: %s", received ? "Yes" : "No", hwid);
    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_is_hwid_received(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_is_hwid_received> testing called for player: %n", id);
    log_to_file(LOG_FILE, "Result: HWID received? %s.", ncl_is_hwid_received(id) ? "Yes" : "No");
    return PLUGIN_HANDLED;
}

/* <=======> */

new const CVAR_STRING[eSandboxCvar][] = {
    "cl_forwardspeed",          "cl_backspeed",         "cl_sidespeed",
    "sensitivity",              "gl_fog",               "cl_minmodels",
    "viewmodel_disable_shift",  "viewmodel_offset_x",   "viewmodel_offset_y",
    "viewmodel_offset_z",       "cl_bobstyle",          "cl_bobcycle",
    "cl_bobup",                 "cl_bob",               "cl_bobamt_vert",
    "cl_bobamt_lat",            "cl_bob_lower_amt",     "cl_rollangle",
    "cl_rollspeed",             "viewmodel_lag_scale",  "viewmodel_lag_speed",
    "cl_crosshair_type",        "cl_crosshair_size",    "cl_crosshair_color",
    "cl_crosshair_translucent", "cl_weather",           "cl_min_t",
    "cl_min_ct",                "cl_corpsestay",        "r_decals",
    "cl_yawspeed",              "cl_pitchspeed",        "cl_fog_density",
    "cl_fog_r",                 "cl_fog_g",             "cl_fog_b",
    "viewmodel_fov",            "camera_movement_scale","camera_movement_interp",
    "cl_bob_camera",            "viewmodel_lag_style",  "hud_deathnotice_max",
    "hud_color_blend",          "hud_color"
};

new const CVAR_VALUES[eSandboxCvar][] = {
    "888",      "888",      "888",
    "3.33",     "2",        "1",
    "1",        "1.11",     "1.11",
    "1.11",     "1",        "0.888",
    "0.66",     "0.011",    "0.333",
    "0.444",    "10",       "5",
    "300",      "6.66",     "9.99",
    "2",        "auto",     "177 177 177",
    "1",        "3",        "2",
    "2",        "17",       "0",
    "110",      "120",      "0",
    "177",      "177",      "177",
    "80",       "10",       "1",
    "1.5",      "2",        "15",
    "1",        "177 177 177 177"
};

public cmd_ncl_test_sandbox_cvars(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "SANDBOX CVAR testing called for player: %n", id);

    ncl_sandbox_cvar_begin(id);
    for (new eSandboxCvar:i; i < eSandboxCvar; i++) {
        ncl_write_sandbox_cvar(i, CVAR_VALUES[any:i]);
    }
    ncl_sandbox_cvar_end();

    for (new eSandboxCvar:i; i < eSandboxCvar; i++) {
        query_client_cvar(id, CVAR_STRING[i], "checkCvarValue");
    }

    return PLUGIN_HANDLED;
}

public checkCvarValue(id, const cvar[], const value[], const param[]) {
    static any:successfulTest;
    static any:testsPassed;

    for (new eSandboxCvar:i; i < eSandboxCvar; i++) {
        if (strcmp(cvar, CVAR_STRING[i]) == 0) {
            log_to_file(LOG_FILE, "CVAR <%s> EXPECTED VALUE: %s ACTUAL VALUE: %s.", cvar, CVAR_VALUES[i], value);

            if (strcmp(value, CVAR_VALUES[i]) == 0) {
                successfulTest++;
            }
        }
    }

    testsPassed++;

    if (successfulTest == eSandboxCvar && testsPassed == eSandboxCvar) {
        log_to_file(LOG_FILE, "<SANDBOX CVAR testing was SUCCESSFUL>", id);
        successfulTest = 0;
        testsPassed = 0;

        #if defined AUTO_RESTORE_CVAR_VALUES
        cmd_ncl_restore_cvars_values(id);
        #endif
    }
    else if (successfulTest != eSandboxCvar && testsPassed == eSandboxCvar) {
        log_to_file(LOG_FILE, "[!] SANDBOX CVAR testing FAILED [!]", id);
        successfulTest = 0;
        testsPassed = 0;

        #if defined AUTO_RESTORE_CVAR_VALUES
        cmd_ncl_restore_cvars_values(id);
        #endif
    }
}

public cmd_ncl_restore_cvars_values(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "CVARS from SANDBOX are restored for player: %n", id);

    ncl_sandbox_cvar_begin(id);
    for (new eSandboxCvar:i; i < eSandboxCvar; i++) {
        ncl_write_sandbox_cvar(i, "");
    }
    ncl_sandbox_cvar_end();

    return PLUGIN_HANDLED;
}

/* <=======> */

new const TEST_SKIN_MODEL[] = "models/v_ak47_with_skins.mdl";
const SKIN = 1;

public cmd_ncl_test_viewmodelfx_skin(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_write_renderbody> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check a skin changing of view model. If you see not a standart model, the test was successful.");

    rg_give_item(id, "weapon_ak47");
    engclient_cmd(id, "weapon_ak47");
    set_entvar(id, var_viewmodel, TEST_SKIN_MODEL);

    ncl_viewmodelfx_begin(id);
    ncl_write_renderskin(SKIN);
    ncl_viewmodelfx_end();

    return PLUGIN_HANDLED;
}

/* <=======> */

new const TEST_BODY_MODEL[] = "models/v_m4a1_with_body.mdl";
const BODY = 7;

public cmd_ncl_test_viewmodelfx_body(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_write_renderbody> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check a body changing of view model. If you see not a standart model, the test was successful.");

    rg_give_item(id, "weapon_m4a1");
    engclient_cmd(id, "weapon_m4a1");
    set_entvar(id, var_viewmodel, TEST_BODY_MODEL);

    ncl_viewmodelfx_begin(id);
    ncl_write_renderbody(BODY);
    ncl_viewmodelfx_end();

    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_test_viewmodelfx_render(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVES <ncl_write_renderfx, ncl_write_rendercolor, ncl_write_rendermode, ncl_write_renderamt> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check the glowing of view model.");

    ncl_viewmodelfx_begin(id);
    ncl_write_renderfx(kRenderFxNone);
    ncl_write_rendercolor(0, 0, 0);
    ncl_write_rendermode(kRenderTransAlpha);
    ncl_write_renderamt(128);
    ncl_viewmodelfx_end();

    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_restore_viewmodelfx(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "All viewmodelfx have been reset for player: %n", id);

    ncl_viewmodelfx_begin(id);
    ncl_write_renderfx(kRenderFxNone);
    ncl_write_rendercolor(0, 0, 0);
    ncl_write_rendermode(kRenderNormal);
    ncl_write_renderamt(0);
    ncl_write_renderskin(0);
    ncl_write_renderbody(0);
    ncl_viewmodelfx_end();

    return PLUGIN_HANDLED;
}

/* <=======> */

new const TEST_OVERRIDE_WEAPON_SOUND[] = "weapons/glock18-2.wav";
new const TEST_OVERRIDE_WEAPON_SOUND_REPLACEMENT[] = "weapons/awp1.wav";
new const TEST_OVERRIDE_WEAPON_NAME[] = "weapon_glock18";

stock give_or_find_weapon(id, const weapon_name[]) {
    new ent = rg_give_item(id, weapon_name);
    if (ent > 0)
        return ent;

    new search_ent;
    while ((search_ent = engfunc(EngFunc_FindEntityByString, search_ent, "classname", weapon_name)) > 0) {
        if (get_entvar(search_ent, var_owner) == id)
            return search_ent;
    }

    return -1;
}

public cmd_ncl_test_override_weapon_sound(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    new weapon_ent = give_or_find_weapon(id, TEST_OVERRIDE_WEAPON_NAME);
    if (weapon_ent <= 0) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_override_weapon_sound> Failed to give or find %s for player: %n", TEST_OVERRIDE_WEAPON_NAME, id);
        return PLUGIN_HANDLED;
    }

    engclient_cmd(id, TEST_OVERRIDE_WEAPON_NAME);

    log_to_file(LOG_FILE, "NATIVE <ncl_override_weapon_sound> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check a sound changing of glock18 shot.");
    log_to_file(LOG_FILE, "* Original: %s -> Replacement: %s. Weapon ent: %d", TEST_OVERRIDE_WEAPON_SOUND, TEST_OVERRIDE_WEAPON_SOUND_REPLACEMENT, weapon_ent);

    ncl_override_weapon_sound(weapon_ent, TEST_OVERRIDE_WEAPON_SOUND, TEST_OVERRIDE_WEAPON_SOUND_REPLACEMENT);

    return PLUGIN_HANDLED;
}

public cmd_ncl_test_override_weapon_sound_clear(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    new weapon_ent = give_or_find_weapon(id, TEST_OVERRIDE_WEAPON_NAME);
    if (weapon_ent <= 0) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_override_weapon_sound_clear> Failed to find %s for player: %n", TEST_OVERRIDE_WEAPON_NAME, id);
        return PLUGIN_HANDLED;
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_override_weapon_sound_clear> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* Clearing sound override for %s (ent: %d)", TEST_OVERRIDE_WEAPON_NAME, weapon_ent);

    ncl_override_weapon_sound_clear(weapon_ent);

    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_invert_mouse(id) {
    new bool:invert_pitch;
    new bool:invert_yaw;
    
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }

        invert_pitch = read_argv_int(2) != 0;
        invert_yaw = read_argv_int(3) != 0;
    }
    else {
        invert_pitch = read_argv_int(1) != 0;
        invert_yaw = read_argv_int(2) != 0;
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_invert_mouse> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check that mouse pitch is %s and yaw is %s", invert_pitch ? "inverted" : "normal", invert_yaw ? "inverted" : "normal");

    ncl_invert_mouse(id, invert_pitch, invert_yaw);

    return PLUGIN_HANDLED;
}

/* <=======> */

const Float:FOV_TIME = 2.0;

public cmd_ncl_setfov(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_setfov> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check a FOV changing.");

    ncl_setfov(id, 120, FOV_TIME);
    set_task(FOV_TIME, "restore_fov", id);

    return PLUGIN_HANDLED;
}

public restore_fov(id) {
    log_to_file(LOG_FILE, "FOV automatically restored to 90 for player: %n", id);

    ncl_setfov(id, 90, FOV_TIME);
}

/* <=======> */

public cmd_ncl_hudsprite_set(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_send_hud_sprite> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check sprites on screen in game.");

    // left-top
    ncl_send_hud_sprite(
        .id = id,
        .channel = 0,
        .sprite_path = HUD_SPRITE_KILL,
        .sprite_color = _,
        .alpha = _,
        .frame = _,
        .framerate = _,
        .in_time = _,
        .hold_time = 5.0,
        .out_time = 1.0,
        .x = 0.0,
        .y = 0.0,
        .sprite_rect = { 100, 0, 200, 100 },
        .scale_x = _,
        .scale_y = _
    )

    // left-center x-scaled
    ncl_send_hud_sprite(
        .id = id,
        .channel = 1,
        .sprite_path = HUD_SPRITE_KILL,
        .sprite_color = _,
        .alpha = _,
        .frame = _,
        .framerate = _,
        .in_time = 3.0,
        .hold_time = 6.0,
        .out_time = 3.0,
        .x = 0.0,
        .y = -1.0,
        .sprite_rect = { 100, 0, 200, 100 },
        .scale_x = 2.0,
        .scale_y = _
    )

    // left-bottom y-scaled
    ncl_send_hud_sprite(
        .id = id,
        .channel = 2,
        .sprite_path = HUD_SPRITE_KILL,
        .sprite_color = _,
        .alpha = _,
        .frame = _,
        .framerate = _,
        .in_time = 1.0,
        .hold_time = _,
        .out_time = _,
        .x = 0.0,
        .y = 1.0,
        .sprite_rect = { 100, 0, 200, 100 },
        .scale_x = _,
        .scale_y = 4.0
    )

    // right-top-red
    ncl_send_hud_sprite(
        .id = id,
        .channel = 3,
        .sprite_path = HUD_SPRITE_KILL,
        .sprite_color = { 255, 0, 0 },
        .alpha = _,
        .frame = _,
        .framerate = _,
        .in_time = 1.0,
        .hold_time = _,
        .out_time = _,
        .x = 1.0,
        .y = 0.0,
        .sprite_rect = { 100, 0, 200, 100 },
        .scale_x = _,
        .scale_y = _
    )

    // center / auto-size
    ncl_send_hud_sprite(
        .id = id,
        .channel = 4,
        .sprite_path = HUD_SPRITE_BLACK_HOLE,
        .sprite_color = _,
        .alpha = _,
        .frame = _,
        .framerate = 2.0,
        .in_time = _,
        .hold_time = _,
        .out_time = _,
        .x = -1.0,
        .y = -1.0,
        .sprite_rect = _,
        .scale_x = _,
        .scale_y = _
    )

    // right-bottom + auto-size + alpha
    ncl_send_hud_sprite(
        .id = id,
        .channel = 32,
        .sprite_path = HUD_SPRITE_BLACK_HOLE,
        .sprite_color = _,
        .alpha = 127,
        .frame = _,
        .framerate = _,
        .in_time = 2.0,
        .hold_time = 2.0,
        .out_time = 2.0,
        .x = 1.0,
        .y = 1.0,
        .sprite_rect = _,
        .scale_x = _,
        .scale_y = _,
        .rendermode = kRenderNormal
    )

    // Full-screen sprite on the last HUD channel.
    ncl_send_hud_sprite_full_screen(
        .id = id,
        .channel = MAX_HUD_SPRITE_CHANNELS - 1,
        .sprite_path = HUD_SPRITE_KILL,
        .sprite_color = _,
        .alpha = _,
        .frame = _,
        .framerate = _,
        .in_time = _,
        .hold_time = _,
        .out_time = _
    )

    return PLUGIN_HANDLED;
}

/* <=======> */

public cmd_ncl_hudsprite_clear(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_clear_hud_sprite> testing called for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check clearing sprites on screen in game.");

    for (new i = 0; i < MAX_HUD_SPRITE_CHANNELS; ++i) {
       ncl_clear_hud_sprite(id, i);
    }

    return PLUGIN_HANDLED;
}

/* <=== END NATIVES ===> */

/* <== PRECACHE ==> */

public plugin_precache() {
    // nc_radar 1 sprite 7 radar/sample 0 0 0 1 0.15 0.15 1 0 0 0 0 0 0 1
    ncl_upload_file("sprites/radar/sample.spr", "sprites/test_nextclient/radar640.spr");
    precache_model(TEST_SKIN_MODEL);
    precache_model(TEST_BODY_MODEL);

    precache_model(HUD_SPRITE_KILL);
    precache_model(HUD_SPRITE_BLACK_HOLE);

#if defined TEST_PRECACHE_AND_REPLACE_DEFAULT_MODELS
    test_ncl_precache_and_replace_default_model();
#endif

#if defined TEST_PRECACHE_AND_REPLACE_DEFAULT_SOUNDS
    test_ncl_precache_and_replace_default_sound();
#endif

#if defined TEST_PRECACHE_AND_REPLACE_HUD
    test_ncl_upload_file();
#endif

#if defined TEST_WEAPON_MATERIALS
    test_ncl_mat_upload_preset();
#endif

#if defined TEST_PRECACHE_AND_REPLACE_CUSTOM_MODELS
    test_ncl_precache_and_replace_custom_model();
#endif

#if defined TEST_PRECACHE_AND_REPLACE_CUSTOM_SOUNDS
    test_ncl_precache_and_replace_custom_sound();
#endif
}

/* <=======> */

public test_ncl_precache_and_replace_default_model() {
    log_to_file(LOG_FILE, "~ Testing ncl_precache_model() for DEFAULT models is active.");

    ncl_precache_model("models/v_glock18.mdl",  "models/test_nextclient/v_glock18.mdl"  );
    ncl_precache_model("models/v_usp.mdl",      "models/test_nextclient/v_usp.mdl"      );
}

/* <=======> */

public test_ncl_precache_and_replace_default_sound() {
    log_to_file(LOG_FILE, "~ Testing ncl_precache_sound() for DEFAULT sounds is active.");

    ncl_precache_sound("weapons/glock18-1.wav",   "weapons/test_nextclient/glock18-1.wav"   );
    ncl_precache_sound("weapons/glock18-2.wav",   "weapons/test_nextclient/glock18-2.wav"   );
    ncl_precache_sound("weapons/usp_unsil-1.wav", "weapons/test_nextclient/usp_unsil-1.wav" );
    ncl_precache_sound("weapons/usp_unsil-2.wav", "weapons/test_nextclient/usp_unsil-2.wav" );
    ncl_precache_sound("weapons/usp1.wav",        "weapons/test_nextclient/usp1.wav"        );
    ncl_precache_sound("weapons/usp2.wav",        "weapons/test_nextclient/usp2.wav"        );

    ncl_precache_sound("player/pl_step1.wav", "player/test_nextclient/pl_step1.wav" );
    ncl_precache_sound("player/pl_step2.wav", "player/test_nextclient/pl_step2.wav" );
    ncl_precache_sound("player/pl_step3.wav", "player/test_nextclient/pl_step3.wav" );
    ncl_precache_sound("player/pl_step4.wav", "player/test_nextclient/pl_step4.wav" );
}

/* <=======> */

public test_ncl_mat_upload_preset() {
    log_to_file(LOG_FILE, "~ Testing weapon materials is active.");

    // The preset travels as a file, by the same upload as everything else a client needs.
    // Nothing announces it: a binding names it, and that is when the client reads it.
    if (!ncl_upload_file(MAT_PRESET_FILE, MAT_PRESET_FILE)) {
        log_to_file(LOG_FILE, "[ERROR] <material preset> Failed to upload %s", MAT_PRESET_FILE);
        return;
    }

    log_to_file(LOG_FILE, "Material preset uploaded: %s", MAT_PRESET_FILE);
    log_to_file(LOG_FILE, "* Materials require shader rendering. Through-wall rendering also requires NCL_FEATURE_MATERIALS_V1.");
    log_to_file(LOG_FILE, "* golden_*: brass, blotchy, tiled eight times over.");
    log_to_file(LOG_FILE, "* blue_steel_*: blue, evenly scratched, once over.");
    log_to_file(LOG_FILE, "* Two signs apart on purpose - a check where both outcomes look alike is not a check.");
}

public cmd_ncl_test_mat_bind(id) {
    // From the server console the first argument names the player, so everything else is
    // one place further along than it is when a player types the command themselves.
    new bool:from_console = (id == 0);

    if (from_console) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    new material[64];
    read_argv(from_console ? 2 : 1, material, charsmax(material));

    new weapon_ent = give_or_find_weapon(id, MAT_TEST_WEAPON_NAME);
    if (weapon_ent <= 0) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_mat_bind> Failed to give or find %s for player: %n", MAT_TEST_WEAPON_NAME, id);
        return PLUGIN_HANDLED;
    }

    engclient_cmd(id, MAT_TEST_WEAPON_NAME);

    // Without an argument both are put on: only one of the two models is drawn, and which
    // one depends on whether the model replacement is enabled above.
    if (material[0] == EOS) {
        for (new i = 0; i < sizeof(MAT_TEST_MATERIALS); i++) {
            if (!ncl_mat_bind(weapon_ent, MAT_PRESET_FILE, MAT_TEST_MATERIALS[i])) {
                log_to_file(LOG_FILE, "[ERROR] <ncl_mat_bind> Failed for ^"%s^" on ent %d", MAT_TEST_MATERIALS[i], weapon_ent);
                return PLUGIN_HANDLED;
            }
        }

        log_to_file(LOG_FILE, "NATIVE <ncl_mat_bind> every test material put on %s (ent: %d) for player: %n", MAT_TEST_WEAPON_NAME, weapon_ent, id);
    }
    else if (!ncl_mat_bind(weapon_ent, MAT_PRESET_FILE, material)) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_mat_bind> Failed for ^"%s^" on ent %d", material, weapon_ent);
        return PLUGIN_HANDLED;
    }
    else {
        log_to_file(LOG_FILE, "NATIVE <ncl_mat_bind> ^"%s^" put on %s (ent: %d) for player: %n", material, MAT_TEST_WEAPON_NAME, weapon_ent, id);
    }

    log_to_file(LOG_FILE, "* Everyone who can see that weapon should see it, including players who join later.");

    return PLUGIN_HANDLED;
}

public cmd_ncl_test_mat_unbind(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    new weapon_ent = give_or_find_weapon(id, MAT_TEST_WEAPON_NAME);
    if (weapon_ent <= 0) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_mat_unbind> Failed to find %s for player: %n", MAT_TEST_WEAPON_NAME, id);
        return PLUGIN_HANDLED;
    }

    ncl_mat_clear(weapon_ent);

    log_to_file(LOG_FILE, "NATIVE <ncl_mat_clear> called for %s (ent: %d), player: %n", MAT_TEST_WEAPON_NAME, weapon_ent, id);
    log_to_file(LOG_FILE, "* The weapon should go back to its own textures.");

    return PLUGIN_HANDLED;
}

public cmd_ncl_test_mat_wear(id) {
    new bool:from_console = (id == 0);

    if (from_console) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    new Float:wear = read_argv_float(from_console ? 2 : 1);

    new weapon_ent = give_or_find_weapon(id, MAT_TEST_WEAPON_NAME);
    if (weapon_ent <= 0) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_mat_param> Failed to find %s for player: %n", MAT_TEST_WEAPON_NAME, id);
        return PLUGIN_HANDLED;
    }

    // uWear uses material units: 0.0 is untouched and 1.0 is fully worn.
    if (!ncl_mat_param_all(weapon_ent, "uWear", wear)) {
        log_to_file(LOG_FILE, "[ERROR] <ncl_mat_param_all> Failed for uWear on ent %d", weapon_ent);
        return PLUGIN_HANDLED;
    }

    log_to_file(LOG_FILE, "NATIVE <ncl_mat_param_all> uWear set to %.6f material units on ent %d for player: %n", wear, weapon_ent, id);
    log_to_file(LOG_FILE, "* 0.0 is untouched, 1.0 is fully worn. Bind a material first: a value has nowhere to go without one.");

    return PLUGIN_HANDLED;
}

/* <=======> */

public test_ncl_upload_file() {
    log_to_file(LOG_FILE, "~ Testing ncl_upload_file() for hud.txt and HUD sprites is active.");

    ncl_upload_file("sprites/TBW1.spr",    "sprites/test_nextclient/TBW1.spr"  );
    ncl_upload_file("sprites/TBW2.spr",    "sprites/test_nextclient/TBW2.spr"  );
    ncl_upload_file("sprites/TBW3.spr",    "sprites/test_nextclient/TBW3.spr"  );
    ncl_upload_file("sprites/TBW4.spr",    "sprites/test_nextclient/TBW4.spr"  );
    ncl_upload_file("sprites/TBW5.spr",    "sprites/test_nextclient/TBW5.spr"  );
    ncl_upload_file("sprites/TBW6.spr",    "sprites/test_nextclient/TBW6.spr"  );
    ncl_upload_file("sprites/TBW7.spr",    "sprites/test_nextclient/TBW7.spr"  );
    ncl_upload_file("sprites/TDW.spr",     "sprites/test_nextclient/TDW.spr"   );
    ncl_upload_file("sprites/THUD.spr",    "sprites/test_nextclient/THUD.spr"  );

    ncl_upload_file("sprites/radar640.spr",        "sprites/test_nextclient/radar640.spr"          );
    ncl_upload_file("sprites/radaropaque640.spr",  "sprites/test_nextclient/radaropaque640.spr"    );

    for (new WeaponIdType:weaponID = WEAPON_P228; weaponID <= WEAPON_P90; weaponID++) {
        if (weaponID == WEAPON_GLOCK) {
            continue;
        }

        new weaponName[MAX_NAME_LENGTH];
        rg_get_weapon_info(weaponID, WI_NAME, weaponName, charsmax(weaponName));

        ncl_upload_file(fmt("sprites/%s.txt", weaponName), fmt("sprites/test_nextclient/%s.txt", weaponName));\
    }

    ncl_upload_file("sprites/weapon_shieldgun.txt", "sprites/test_nextclient/weapon_shieldgun.txt");

    ncl_upload_hudtxt("sprites/test_nextclient/hud.txt");
}

/* <=======> */

new g_chickModelIndex;

public test_ncl_precache_and_replace_custom_model() {
    log_to_file(LOG_FILE, "~ Testing ncl_precache_model() for CUSTOM models is active.");

    g_chickModelIndex = ncl_precache_model("models/test_nextclient/chick.mdl", "models/test_nextclient/chick_HD.mdl");

    RegisterHookChain(RG_CBasePlayer_Spawn, "RG_CBasePlayer_Spawn_post", true);
}

public RG_CBasePlayer_Spawn_post(id) {
    if (!is_user_alive(id)) {
        return;
    }

    CreateChick(id);
}

CreateChick(id) {
    new chick = rg_create_entity("info_target");

    set_entvar(chick, var_modelindex, g_chickModelIndex);

    new Float:origin[3];
    get_CoordPointInDirView(id, 64.0, origin);

    engfunc(EngFunc_SetOrigin, chick, origin);
    engfunc(EngFunc_DropToFloor, chick);
}

// https://dev-cs.ru/threads/222/page-9#post-81453
stock get_CoordPointInDirView(const index, const Float:dist, Float:output[3]) {
    new Float:start_origins[3];
    pev(index, pev_origin, start_origins);

    new Float:angles[3];
    pev(index, pev_v_angle, angles);

    new Float:end_origins[3];
    end_origins[0] = start_origins[0] + dist * floatcos(angles[1], degrees) * floatabs(floatcos(angles[0], degrees));
    end_origins[1] = start_origins[1] + dist * floatsin(angles[1], degrees) * floatabs(floatcos(angles[0], degrees));
    end_origins[2] = start_origins[2];

    engfunc(EngFunc_TraceLine, start_origins, end_origins, DONT_IGNORE_MONSTERS, index, 0);
    get_tr2(0, TR_vecEndPos, end_origins);

    output[0] = end_origins[0];
    output[1] = end_origins[1];
    output[2] = end_origins[2];
}

/* <=======> */

public test_ncl_precache_and_replace_custom_sound() {
    log_to_file(LOG_FILE, "~ Testing ncl_precache_sound() for CUSTOM sounds is active.");
    
    ncl_precache_sound("test_nextclient/sound_for_all.wav", "test_nextclient/sound_for_nextclient.wav");

    set_task_ex(3.0, "sendSound", .flags = SetTask_Repeat);
}

public sendSound() {
    for (new player = 1; player <= MaxClients; player++) {
        if (!is_user_connected(player)) {
            continue;
        }

        rg_send_audio(player, "test_nextclient/sound_for_all.wav");
    }
}

/* <=== END PRECACHE ===> */

/* <== OTHER TEST FUNCS ==> */

public cmd_ncl_add_health(id) {
    if (id == 0) {
        id = find_player_ex(FindPlayer_MatchUserId, read_argv_int(1));

        if (id == 0) {
            log_amx("Player with userid #%i not found.", read_argv_int(1));
            return PLUGIN_HANDLED;
        }
    }

    if (!is_user_alive(id)) {
        return PLUGIN_HANDLED;
    }

    log_to_file(LOG_FILE, "Testing HUD limit health for player: %n", id);
    log_to_file(LOG_FILE, "* You should manually check a visual health in game.");

    set_entvar(id, var_health, 99999999.0);
    return PLUGIN_HANDLED;
}

/* <=======> */

public start_autotests(id) {
    cmd_ncl_is_client_api_ready(id);
    cmd_ncl_is_using_nextclient(id);
    cmd_ncl_get_nextclient_version(id);
    cmd_ncl_get_supported_features(id);
    cmd_ncl_test_sandbox_cvars(id);
}

/* <=== END OTHER FUNCS ===> */

/* <=== RADAR ===> */

bool:radar_integer(arg, &value) {
    new text[32], end;
    new length = read_argv(arg, text, charsmax(text));
    value = strtol(text, end, 10);

    return end > 0 && end == length && length < charsmax(text);
}

bool:radar_number(arg, &Float:value) {
    new text[32], end;
    new length = read_argv(arg, text, charsmax(text));
    value = strtof(text, end);

    return end > 0 && end == length && length < charsmax(text);
}

bool:radar_position(arg, Float:origin[3]) {
    return radar_number(arg, origin[0]) && radar_number(arg + 1, origin[1]) && radar_number(arg + 2, origin[2]);
}

bool:radar_apply(target, const operation[], argc) {
    new id, text[100], Float:origin[3], lifetime;

    if (equal(operation, "reset") && argc == 3) {
        return ncl_radar_reset(target);
    }

    if (equal(operation, "signal") && (argc == 4 || argc == 5)) {
        new mode, show_self;

        return radar_integer(3, mode) && (argc == 4 || radar_integer(4, show_self))
            && ncl_radar_set_signal(target, mode, .show_self = bool:show_self);
    }

    if (equal(operation, "enemies") && argc == 4) {
        new show;

        return radar_integer(3, show) && ncl_radar_set_enemies(target, .show = bool:show);
    }

    if ((equal(operation, "player") || equal(operation, "name")) && (argc == 4 || argc == 5)) {
        new by_name = equal(operation, "name");
        new show;

        if (!radar_integer(3, id)) {
            return false;
        }

        if (argc == 4) {
            return by_name ? ncl_radar_clear_player_name_visibility(target, id) : ncl_radar_clear_player_visibility(target, id);
        }

        if (!radar_integer(4, show)) {
            return false;
        }

        if (by_name) {
            return ncl_radar_set_player_name_visibility(target, id, .show = bool:show);
        }

        return ncl_radar_set_player_visibility(target, id, .show = bool:show);
    }

    if ((equal(operation, "color") || equal(operation, "teamcolor")) && (argc == 4 || argc == 7)) {
        new by_team = equal(operation, "teamcolor");
        new red, green, blue;

        if (!radar_integer(3, id)) {
            return false;
        }

        if (argc == 4) {
            return by_team ? ncl_radar_clear_team_color(target, id) : ncl_radar_clear_player_color(target, id);
        }

        return radar_integer(4, red) && radar_integer(5, green) && radar_integer(6, blue)
            && (by_team ? ncl_radar_set_team_color(target, id, red, green, blue) : ncl_radar_set_player_color(target, id, red, green, blue));
    }

    if (equal(operation, "policy") && argc == 6) {
        new names, Float:low, Float:high;

        return radar_integer(3, names) && radar_number(4, low) && radar_number(5, high)
            && ncl_radar_set_policy(target, names, low, high);
    }

    if (equal(operation, "sites") && argc == 4) {
        read_argv(3, text, charsmax(text));

        return (equal(text, "local") || equal(text, "clear"))
            && ncl_radar_clear_sites(target, bool:equal(text, "local"));
    }

    if (equal(operation, "site") && argc == 8) {
        read_argv(7, text, charsmax(text));

        if (equal(text, "-")) {
            text[0] = EOS;
        }

        return radar_integer(3, id) && radar_position(4, origin) && ncl_radar_set_site(target, id, origin, text);
    }

    if (equal(operation, "sprite") && (14 <= argc <= 21)) {
        new Float:fps = 10.0, frame, entity, follow, pin, Float:pin_scale = 1.0, playback = NCL_RADAR_PLAY_LOOP;
        new units, Float:width, Float:height, layer, priority;

        read_argv(4, text, charsmax(text));

        if (!radar_integer(3, id) || !radar_position(5, origin) || !radar_integer(8, units)
            || !radar_number(9, width) || !radar_number(10, height) || !radar_integer(11, layer)
            || !radar_integer(12, priority) || !radar_integer(13, lifetime)) {
            return false;
        }

        if ((argc >= 15 && !radar_number(14, fps))
            || (argc >= 16 && !radar_integer(15, frame))
            || (argc >= 17 && !radar_integer(16, entity))
            || (argc >= 18 && !radar_integer(17, follow))
            || (argc >= 19 && !radar_integer(18, pin))
            || (argc >= 20 && !radar_number(19, pin_scale))
            || (argc >= 21 && !radar_integer(20, playback))) {
            return false;
        }

        return ncl_radar_set_sprite(
            target,
            id,
            text,
            origin,
            units,
            width,
            height,
            layer,
            priority,
            .round_only = bool:lifetime,
            .fps = fps,
            .frame = frame,
            .entity = entity,
            .follow = follow,
            .pin_to_edge = bool:pin,
            .pin_scale = pin_scale,
            .playback = playback
        );
    }

    if (equal(operation, "remove") && argc == 4) {
        return radar_integer(3, id) && ncl_radar_remove_sprite(target, id);
    }

    if (equal(operation, "cover") && argc == 3) {
        return ncl_radar_clear_cover(target);
    }

    if (equal(operation, "cover") && (8 <= argc <= 13)) {
        new red, green, blue, keep_border, alpha = 255, Float:fps = 10.0, frame, playback = NCL_RADAR_PLAY_LOOP;

        read_argv(6, text, charsmax(text));

        if (equal(text, "-")) {
            text[0] = EOS;
        }

        if (!radar_integer(3, red) || !radar_integer(4, green) || !radar_integer(5, blue) || !radar_integer(7, lifetime)) {
            return false;
        }

        if ((argc >= 9 && !radar_integer(8, keep_border))
            || (argc >= 10 && !radar_integer(9, alpha))
            || (argc >= 11 && !radar_number(10, fps))
            || (argc >= 12 && !radar_integer(11, frame))
            || (argc >= 13 && !radar_integer(12, playback))) {
            return false;
        }

        return ncl_radar_set_cover(
            target,
            red,
            green,
            blue,
            text,
            .round_only = bool:lifetime,
            .keep_border = bool:keep_border,
            .alpha = alpha,
            .fps = fps,
            .frame = frame,
            .playback = playback
        );
    }

    return false;
}

public cmd_nc_radar() {
    new target, operation[16], argc = read_argc();

    if (argc == 2) {
        read_argv(1, operation, charsmax(operation));

        if (equal(operation, "alloc")) {
            server_print("nc_radar: reserved sprite ID %d", ncl_radar_alloc_sprite_id());
            return PLUGIN_HANDLED;
        }
    }

    read_argv(2, operation, charsmax(operation));

    if (argc >= 3 && radar_integer(1, target) && (target == 0 || (1 <= target <= MaxClients && is_user_connected(target)))) {
        if (target && equal(operation, "status") && argc == 3) {
            new bool:supported = (ncl_get_supported_features(target) & NCL_FEATURE_ADVANCED_RADAR_V1) != eFeaturesFlags:0;

            server_print("nc_radar: slot %d, NCL_FEATURE_ADVANCED_RADAR_V1: %d", target, supported);
            return PLUGIN_HANDLED;
        }

        if (radar_apply(target, operation, argc)) {
            server_print("nc_radar: accepted %s for slot %d", operation, target);
            return PLUGIN_HANDLED;
        }
    }

    server_print("nc_radar alloc | nc_radar <slot|0> <status|policy|signal|color|teamcolor|enemies|player|name|site|sites|sprite|remove|cover|reset> [args]: invalid command, target or limit");
    return PLUGIN_HANDLED;
}
