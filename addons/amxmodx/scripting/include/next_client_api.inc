#if defined _next_client_api_included
    #endinput
#endif
#define _next_client_api_included

#if AMXX_VERSION_NUM >= 175
#pragma reqlib nextclientapi
 #if !defined AMXMODX_NOAUTOLOAD
  #pragma loadlib nextclientapi
 #endif
#else
#pragma library nextclientapi
#endif

// Use these IDs with ncl_write_sandbox_cvar(). Later entries require the indicated client version.
enum eSandboxCvar
{
    SC_cl_forwardspeed = 0,
    SC_cl_backspeed,
    SC_cl_sidespeed,
    SC_sensitivity,
    SC_gl_fog,
    SC_cl_minmodels,
    SC_viewmodel_disable_shift,
    SC_viewmodel_offset_x,
    SC_viewmodel_offset_y,
    SC_viewmodel_offset_z,
    SC_cl_bobstyle,
    SC_cl_bobcycle,
    SC_cl_bobup,
    SC_cl_bob,
    SC_cl_bobamt_vert,
    SC_cl_bobamt_lat,
    SC_cl_bob_lower_amt,
    SC_cl_rollangle,
    SC_cl_rollspeed,
    SC_viewmodel_lag_scale,
    SC_viewmodel_lag_speed,
    // since NextClient 2.1.4
    SC_cl_crosshair_type,
    SC_cl_crosshair_size,
    SC_cl_crosshair_color,
    SC_cl_crosshair_translucent,
    // since NextClient 2.1.8
    SC_cl_weather,
    // since NextClient 2.1.10
    SC_cl_min_t,
    SC_cl_min_ct,
    SC_cl_corpsestay,
    SC_r_decals,
    // since NextClient 2.2.0
    SC_cl_yawspeed,
    SC_cl_pitchspeed,
    // since NextClient 2.4.0
    SC_cl_fog_density,
    SC_cl_fog_r,
    SC_cl_fog_g,
    SC_cl_fog_b,
    SC_viewmodel_fov,
    // since NextClient 2.5.0
    SC_camera_movement_scale,
    SC_camera_movement_interp,
    SC_cl_bob_camera,
    SC_viewmodel_lag_style,
    SC_hud_deathnotice_max,
    // since NextClient 2.6.0
    SC_hud_color_blend,
    SC_hud_color
}

// Verification status returned by ncl_is_using_nextclient().
enum eNclUsing {
    NCL_NOT_USING,
    NCL_DECLARE_USING,
    NCL_USING_VERIFICATED
}

// Bit flags returned by ncl_get_supported_features(). Test each required flag independently.
enum eFeaturesFlags (<<= 1) {
    NCL_FEATURE_CVARS_SANDBOX = 1,
    NCL_FEATURE_VIEWMODEL_FX,
    NCL_FEATURE_PRIVATE_PRECACHE,
    NCL_FEATURE_VERIFICATION,
    NCL_FEATURE_HUD_SPRITE,
    NCL_FEATURE_HUD_SPRITE_RENDERMODE,
    NCL_FEATURE_DEATHMSG_WPN_ICON,
    NCL_FEATURE_WEAPON_SOUND_OVERRIDE,
    FEATURE_INVERT_MOUSE,
    // Reported independently of the client version.
    NCL_FEATURE_MATERIALS_V1,
    NCL_FEATURE_ADVANCED_RADAR_V1,
    // Extended ammo and armor require stable NextClient 2.6.0 or later.
    NCL_FEATURE_EXTENDED_AMMO
}

// Client-reported platform returned by ncl_get_client_platform().
enum eNclPlatform {
    NCL_PLATFORM_UNKNOWN = -1,
    NCL_PLATFORM_WIN = 0,
    NCL_PLATFORM_LINUX = 1
}

/**
 * Called once per connection when the module recognizes NextClient and the player has entered the game. Send
 * initial HUD, view, and sandbox messages here.
 *
 * Readiness also applies to unverified clients. Check ncl_is_using_nextclient() for verification and
 * ncl_get_client_hwid() for an available hardware ID. Feature support can change during play.
 *
 * @param id       Player index.
 *
 * @noreturn
 */
forward ncl_client_api_ready(id);

/**
 * Called at most once per connection when the module accepts a verified player's hardware ID (HWID).
 *
 * This can happen during connection setup, before ncl_client_api_ready(). Wait for API readiness before
 * sending client messages. A verified player may have no HWID.
 *
 * @param id       Player index.
 * @param hwid     Validated SHA-256 digest as NCL_HWID_LENGTH lowercase hexadecimal characters.
 *
 * @noreturn
 */
forward ncl_hwid_received(id, const hwid[]);

/**
 * Checks whether the player has reached ncl_client_api_ready() on this connection.
 *
 * @param id       Player index.
 *
 * @return         True once ready, including inside the forward. False for bots and all other clients until
 *                 ready.
 * @error          Invalid player index.
 */
native bool:ncl_is_client_api_ready(id);

/**
 * Returns the current NextClient verification status.
 *
 * NCL_NOT_USING means the module has no NextClient declaration for this player. NCL_DECLARE_USING means the
 * client claims to use NextClient without verification. This claim can be forged. NCL_USING_VERIFICATED
 * means the client passed verification. Check HWID availability separately.
 *
 * @param id       Player index.
 *
 * @return         An eNclUsing value. Bots return NCL_NOT_USING.
 * @error          Invalid player index.
 */
native eNclUsing:ncl_is_using_nextclient(id);

/**
 * Reads the reported version. Compare the components explicitly when a feature requires a minimum version.
 * Use ncl_get_supported_features() for capabilities advertised independently.
 *
 * @param id       Player index.
 * @param major    Receives the major version.
 * @param minor    Receives the minor version.
 * @param patch    Receives the patch version.
 *
 * @return         True if the module recognizes NextClient, even if the reported version could not be parsed
 *                 and the components are still zero. False otherwise.
 * @error          Invalid player index.
 */
native bool:ncl_get_nextclient_version(id, &major = 0, &minor = 0, &patch = 0);

/**
 * Returns the current feature mask. The client can add or withdraw materials_v1 and advanced_radar_v1
 * independently during play. The module derives other flags from the reported version. For version 2.6.0,
 * NCL_FEATURE_EXTENDED_AMMO becomes available only after the first valid feature list, even if it is empty.
 * The 2.6.0 previews never send this list. NCL_FEATURE_VERIFICATION indicates support for verification.
 * Check ncl_is_using_nextclient() for the player's actual status.
 *
 * @param id       Player index.
 *
 * @return         Bitwise combination of eFeaturesFlags values, or 0 if no features are known.
 * @error          Invalid player index.
 */
native eFeaturesFlags:ncl_get_supported_features(id);

/**
 * Reads the operating system reported by the client. The platform is unverified and can be forged. Do not
 * use it to grant privileges.
 *
 * @param id       Player index.
 *
 * @return         NCL_PLATFORM_WIN or NCL_PLATFORM_LINUX, or NCL_PLATFORM_UNKNOWN if no platform is
 *                 available.
 * @error          Invalid player index.
 */
native eNclPlatform:ncl_get_client_platform(id);

// Length of the hexadecimal HWID, excluding the terminating null.
#define NCL_HWID_LENGTH 64

/**
 * Copies the verified HWID if available. Check the return value even in ncl_client_api_ready().
 *
 * @param id       Player index.
 * @param hwid     Output buffer. Allocate NCL_HWID_LENGTH + 1 cells for the full string and terminator.
 * @param len      Maximum characters to copy, excluding the terminator. Pass charsmax(hwid).
 *
 * @return         True if the HWID is available, even if truncated. False otherwise, with an empty string.
 * @error          Invalid player index.
 */
native bool:ncl_get_client_hwid(id, hwid[], len);

/**
 * Checks whether the module has accepted a hardware ID for this connection.
 *
 * @param id       Player index.
 *
 * @return         True if ncl_get_client_hwid() can supply the HWID, false otherwise.
 * @error          Invalid player index.
 */
native bool:ncl_is_hwid_received(id);

/**
 * Starts a sandbox cvar message. Call ncl_write_sandbox_cvar() for each change, then ncl_sandbox_cvar_end()
 * before starting another message. For initial changes, wait for ncl_client_api_ready().
 *
 * @param id       Index of a player whose client API is ready.
 *
 * @return         1 for a human player, 0 for a bot.
 * @error          Invalid player index or a sandbox message already in progress.
 */
native ncl_sandbox_cvar_begin(id);

/**
 * Finishes the sandbox message for the player selected by ncl_sandbox_cvar_begin().
 *
 * @return         1 on success.
 * @error          Called without an open sandbox message during play.
 */
native ncl_sandbox_cvar_end();

/**
 * Adds a cvar change to the open sandbox message. The client ignores values containing a newline or
 * semicolon.
 *
 * @param cvar     Cvar from eSandboxCvar supported by this client version.
 * @param value    Value to lock, or an empty string to restore the original value and unlock the cvar.
 *
 * @return         1 on success.
 * @error          Called without an open sandbox message during play.
 */
native ncl_write_sandbox_cvar(eSandboxCvar:cvar, const value[]);

/**
 * Sets the render mode in the open viewmodel message.
 *
 * @param rendermode   A kRender* mode, or -1 to clear this override.
 *
 * @return             1 on success.
 * @error              No viewmodel message is open.
 */
native ncl_write_rendermode(rendermode);

/**
 * Sets the render amount in the open viewmodel message.
 *
 * @param renderamt   Render amount from 0 to 255, or -1 to clear this override.
 *
 * @return            1 on success.
 * @error             No viewmodel message is open.
 */
native ncl_write_renderamt(renderamt);

/**
 * Sets the color in the open viewmodel message.
 *
 * @param r        Red from 0 to 255, or -1 to clear the entire color override.
 * @param g        Green from 0 to 255. Ignored when r is -1.
 * @param b        Blue from 0 to 255. Ignored when r is -1.
 *
 * @return         1 on success.
 * @error          No viewmodel message is open.
 */
native ncl_write_rendercolor(r, g, b);

/**
 * Sets the rendering effect in the open viewmodel message.
 *
 * @param renderfx   A kRenderFx* effect, or -1 to clear this override.
 *
 * @return           1 on success.
 * @error            No viewmodel message is open.
 */
native ncl_write_renderfx(renderfx);

/**
 * Sets the skin in the open viewmodel message.
 *
 * @param renderskin   Zero-based skin family index from 0 to 255, or -1 to clear this override.
 *
 * @return             1 on success.
 * @error              No viewmodel message is open.
 */
native ncl_write_renderskin(renderskin);

/**
 * Sets the body in the open viewmodel message.
 *
 * @param renderbody   Body value combining the selected model bodygroups, or -1 to clear this override.
 *
 * @return             1 on success.
 * @error              No viewmodel message is open.
 */
native ncl_write_renderbody(renderbody);

/**
 * Starts a message for the player's first-person weapon model. Wait for ncl_client_api_ready() before the
 * first update.
 *
 * Write the fields to change in any order, then call ncl_viewmodelfx_end(). Omitted fields keep their
 * overrides. Avoid setting and resetting the same field in one message. When resetting the render mode and
 * setting the effect, or vice versa, use separate messages.
 *
 * @param id       Index of a player whose client API is ready.
 *
 * @return         1 for a human player, 0 for a bot.
 * @error          Invalid player index or a viewmodel message already in progress.
 */
native ncl_viewmodelfx_begin(id);

/**
 * Sends the accumulated changes to the player selected by ncl_viewmodelfx_begin().
 *
 * @return         1 on success.
 * @error          No viewmodel message is open.
 */
native ncl_viewmodelfx_end();

/**
 * Sets the player's field of view. For an initial change, wait for ncl_client_api_ready().
 *
 * @param id       Index of a player whose client API is ready.
 * @param fov      Target angle in degrees from 1 to 180, or 0 to restore the default.
 * @param time     Transition time in seconds. Use 0.0 for an immediate change.
 *
 * @return         1 for a human player, 0 for a bot.
 * @error          Invalid player index.
 */
native ncl_setfov(id, fov, Float:time);

/**
 * Sets both mouse axis overrides. Check FEATURE_INVERT_MOUSE before sending.
 *
 * @param id             Index of a player whose client API is ready.
 * @param invert_pitch   True to invert vertical aiming, false to restore normal pitch.
 * @param invert_yaw     True to invert horizontal aiming, false to restore normal yaw.
 *
 * @return               1 for a human player, 0 for a bot.
 * @error                Invalid player index.
 */
native ncl_invert_mouse(id, bool:invert_pitch, bool:invert_yaw);

/**
 * Call in plugin_precache() to precache the regular model on the server and register a replacement for
 * clients with NCL_FEATURE_PRIVATE_PRECACHE. The client stores the replacement in the server's private
 * download directory and uses it at the regular model path.
 *
 * @param filepath       Regular model path relative to cstrike/, for example models/v_knife.mdl.
 * @param ncl_filepath   Replacement model on the server, relative to cstrike/.
 *
 * @return               Server precache index of the regular model, or 0 on failure.
 * @error                Cannot register the source file, for example if it is missing or empty.
 */
native ncl_precache_model(const filepath[], const ncl_filepath[]);

/**
 * Call in plugin_precache() to precache the regular sound on the server and register a replacement for
 * clients with NCL_FEATURE_PRIVATE_PRECACHE. Omit the sound/ prefix from both paths. The default client
 * download policy allows WAV and MP3 files.
 *
 * @param filepath       Regular sound path relative to sound/, for example weapons/glock18-1.wav.
 * @param ncl_filepath   Replacement sound on the server, relative to sound/. The client uses it at filepath.
 *
 * @return               Server precache index of the regular sound, or 0 on failure.
 * @error                Cannot register the source file, for example if it is missing or empty.
 */
native ncl_precache_sound(const filepath[], const ncl_filepath[]);

/**
 * Registers a private download without using a server precache slot. Call in plugin_precache(). The server
 * sends the list to clients reporting NextClient 2.4.0 or later. Registering the same client path again
 * keeps the first mapping.
 *
 * Use sprites/ for .spr and .txt, sound/ for .wav and .mp3, and materials/ for .mat, .png and .tga. The
 * client checks both paths. Existing local .spr files take precedence. The client can update its private
 * copies when the server files change. Keep client sprite, text and material paths within 63 bytes,
 * including the directory and extension. For sounds, the 63-byte limit applies after removing sound/.
 *
 * @param filepath_client   Destination path as used by the client, relative to cstrike/.
 * @param filepath_server   Source file on the server, relative to cstrike/.
 *
 * @return                  1 if the server registered the path or already knew it, 0 on failure.
 *                          Registration does not confirm client acceptance or delivery.
 * @error                   Cannot register the source file, for example if it is missing or empty.
 */
native ncl_upload_file(const filepath_client[], const filepath_server[]);

/**
 * Registers a private sprites/hud.txt for NextClient using ncl_upload_file(). Call in plugin_precache().
 *
 * @param filepath_server   Source HUD definition file under sprites/, relative to cstrike/.
 *
 * @noreturn
 * @error                   Cannot register the source file, for example if it is missing or empty.
 */
stock ncl_upload_hudtxt(const filepath_server[])
{
   ncl_upload_file("sprites/hud.txt", filepath_server);
}

// Regular and full-screen HUD sprites share channels 0 to 63 per player. Radar sprites have a separate limit.
stock const MAX_HUD_SPRITE_CHANNELS = 64;

const HUD_SPRITE_DEFAULT_ALPHA = 255;
const HUD_SPRITE_DEFAULT_FRAME = -1;
const Float:HUD_SPRITE_DEFAULT_FRAME_RATE = 1.0;
const Float:HUD_SPRITE_DEFAULT_IN_TIME = 0.0;
const Float:HUD_SPRITE_DEFAULT_HOLD_TIME = 3.0;
const Float:HUD_SPRITE_DEFAULT_OUT_TIME = 1.0;
const Float:HUD_SPRITE_DEFAULT_X = -1.0;
const Float:HUD_SPRITE_DEFAULT_Y = -1.0;
const Float:HUD_SPRITE_DEFAULT_SCALE_X = 1.0;
const Float:HUD_SPRITE_DEFAULT_SCALE_Y = 1.0;

/**
 * Displays a HUD sprite after ncl_client_api_ready(). Replaces any sprite on the same channel, including a
 * full-screen sprite. The client clears it after in_time + hold_time + out_time seconds.
 *
 * @param id             Index of a player whose client API is ready.
 * @param channel        HUD channel from 0 to MAX_HUD_SPRITE_CHANNELS - 1.
 * @param sprite_path    Client path to a .spr file under sprites/.
 * @param sprite_color   Red, green and blue components, each from 0 to 255.
 * @param alpha          Opacity from 0 (transparent) to 255 (opaque).
 * @param frame          Zero-based static frame, or -1 to loop the animation from frame zero.
 * @param framerate      Cycles per second when frame is -1. Use 1.0 for one full cycle per second.
 * @param in_time        Fade-in duration in seconds.
 * @param hold_time      Time at the specified alpha between fades, in seconds.
 * @param out_time       Fade-out duration in seconds.
 * @param x              Horizontal screen fraction from 0.0 to 1.0. Use -1.0 to center or a value between
 *                       -1.0 and 0.0 for an offset from the right edge.
 * @param y              Vertical screen fraction from 0.0 to 1.0. Use -1.0 to center or a value between -1.0
 *                       and 0.0 for an offset from the bottom edge.
 * @param sprite_rect    Left, top, right and bottom crop coordinates in pixels. Four zeros use the entire
 *                       frame.
 * @param scale_x        Positive horizontal scale factor. Use 1.0 for the original width.
 * @param scale_y        Positive vertical scale factor. Use 1.0 for the original height.
 * @param rendermode     A kRender* mode. Requires NCL_FEATURE_HUD_SPRITE_RENDERMODE.
 *
 * @return               1 if the module accepted the call, 0 for a bot.
 * @error                Invalid player index or channel outside the supported range.
 */
native ncl_send_hud_sprite(
    id,
    channel,
    const sprite_path[],
    sprite_color[3] = { 255, 255, 255 },
    alpha = HUD_SPRITE_DEFAULT_ALPHA,
    frame = HUD_SPRITE_DEFAULT_FRAME,
    Float:framerate = HUD_SPRITE_DEFAULT_FRAME_RATE,
    Float:in_time = HUD_SPRITE_DEFAULT_IN_TIME,
    Float:hold_time = HUD_SPRITE_DEFAULT_HOLD_TIME,
    Float:out_time = HUD_SPRITE_DEFAULT_OUT_TIME,
    Float:x = HUD_SPRITE_DEFAULT_X,
    Float:y = HUD_SPRITE_DEFAULT_Y,
    sprite_rect[4] = { 0, 0, 0, 0 },
    Float:scale_x = HUD_SPRITE_DEFAULT_SCALE_X,
    Float:scale_y = HUD_SPRITE_DEFAULT_SCALE_Y,
    rendermode = kRenderTransAdd
);

/**
 * Stretches a sprite to fill the screen after ncl_client_api_ready(). Shares channels with
 * ncl_send_hud_sprite() and replaces the previous sprite on this channel.
 *
 * @param id             Index of a player whose client API is ready.
 * @param channel        HUD channel from 0 to MAX_HUD_SPRITE_CHANNELS - 1.
 * @param sprite_path    Client path to a .spr file under sprites/.
 * @param sprite_color   Red, green and blue components, each from 0 to 255.
 * @param alpha          Opacity from 0 (transparent) to 255 (opaque).
 * @param frame          Zero-based static frame, or -1 to loop the animation from frame zero.
 * @param framerate      Cycles per second when frame is -1. Use 1.0 for one full cycle per second.
 * @param in_time        Fade-in duration in seconds.
 * @param hold_time      Time at the specified alpha between fades, in seconds.
 * @param out_time       Fade-out duration in seconds.
 * @param rendermode     A kRender* mode. Requires NCL_FEATURE_HUD_SPRITE_RENDERMODE.
 *
 * @return               1 if the module accepted the call, 0 for a bot.
 * @error                Invalid player index or channel outside the supported range.
 */
native ncl_send_hud_sprite_full_screen(
    id,
    channel,
    const sprite_path[],
    sprite_color[3] = { 255, 255, 255 },
    alpha = HUD_SPRITE_DEFAULT_ALPHA,
    frame = HUD_SPRITE_DEFAULT_FRAME,
    Float:framerate = HUD_SPRITE_DEFAULT_FRAME_RATE,
    Float:in_time = HUD_SPRITE_DEFAULT_IN_TIME,
    Float:hold_time = HUD_SPRITE_DEFAULT_HOLD_TIME,
    Float:out_time = HUD_SPRITE_DEFAULT_OUT_TIME,
    rendermode = kRenderTransAdd
);

/**
 * Clears the regular or full-screen HUD sprite on one channel after ncl_client_api_ready().
 *
 * @param id        Index of a player whose client API is ready.
 * @param channel   HUD channel from 0 to MAX_HUD_SPRITE_CHANNELS - 1.
 *
 * @return          1 if the module accepted the call, 0 for a bot.
 * @error           Invalid player index or channel outside the supported range.
 */
native ncl_clear_hud_sprite(id, channel);

/**
 * Sets the weapon icon for the next death notice each recipient receives. Call before the server sends
 * DeathMsg, for example in a Ham_Killed pre-hook. Clients with NCL_FEATURE_DEATHMSG_WPN_ICON scale the icon
 * to the height of the notice and keep its aspect ratio.
 *
 * @param sprite_path    Client path to a .spr file under sprites/.
 * @param frame          Zero-based sprite frame from 0 to 255.
 * @param rendermode     A kRender* mode for the icon.
 * @param color          Red, green and blue components, each from 0 to 255.
 * @param alpha          Opacity from 0 (transparent) to 255 (opaque).
 * @param recipient_id   0 for all recipients, or one player index.
 *
 * @return               1 for a broadcast or human recipient, 0 for a bot.
 * @error                Invalid nonzero recipient index.
 */
native ncl_set_wpn_icon_for_next_deathmsg(const sprite_path[], frame = 0, rendermode = kRenderTransAdd, color[] = { 255, 255, 255 }, alpha = 255, recipient_id = 0);

/**
 * Replaces a sound for one weapon entity. NextClient 2.5.0 and later receive the override within the
 * weapon's potentially audible set. The client loads the replacement when applying the override.
 *
 * Use a stock sound or register the file with ncl_upload_file() in plugin_precache(). Include sound/ in the
 * upload paths and omit it from the two paths below. Each path must contain 1 to 189 bytes.
 *
 * @param weapon_id     Index of a live weapon entity whose classname starts with weapon_.
 * @param original      Original sound relative to sound/, for example weapons/glock18-1.wav.
 * @param replacement   Replacement relative to sound/, for example weapons/custom/glock18-1.wav.
 *
 * @return              1 if the entity exists, 0 for a missing or free entity. A return value of 1 does not
 *                      confirm that both paths were registered.
 * @error               Missing or free entity, invalid weapon classname or unregistered weapon.
 */
native ncl_override_weapon_sound(weapon_id, const original[], const replacement[]);

/**
 * Clears all sound replacements on a weapon entity. Clearing an existing weapon with no overrides succeeds.
 *
 * @param weapon_id   Weapon entity index.
 *
 * @return            1 if the entity exists, 0 for a missing or free entity.
 * @error             Missing or free entity.
 */
native ncl_override_weapon_sound_clear(weapon_id);

/**
 * Binds a named material to an entity. Register custom presets and images with ncl_upload_file() in
 * plugin_precache(). A binding follows a weapon when picked up or dropped.
 *
 * Shared bindings apply to current and future recipients. Personal bindings follow shared ones and expire on
 * disconnect. The last applicable binding for a texture wins. Rebinding the same pair in the same scope
 * preserves its position. The client admits up to 16 distinct textures per rendered entity.
 *
 * Recompile material plugins with the include shipped with the module. The compiler supplies recipient = 0
 * when omitted. For all material calls, an invalid or disconnected recipient raises an AMXX native error and
 * leaves settings unchanged.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param preset      Client-relative .mat path. The server accepts up to 189 bytes. The client loads paths
 *                    up to 128 bytes. See ncl_upload_file() for the download limit.
 * @param material    Material name in the preset, 1 to 189 bytes.
 * @param recipient   0 for the shared setting, or a connected player index for a personal setting.
 *
 * @return            1 if the server accepted the binding, 0 if rejected. Success does not confirm client
 *                    rendering.
 * @error             Invalid entity index or recipient, wrong argument count, or empty preset or material
 *                    name.
 */
native ncl_mat_bind(entity, const preset[], const material[], recipient = 0);

/**
 * Removes the exact preset and material pair from the selected scope. Removing a personal binding preserves
 * the shared one. Parameter values remain set.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param preset      Preset path used in ncl_mat_bind(), with the same spelling and case.
 * @param material    Material name used in ncl_mat_bind(), with the same spelling and case.
 * @param recipient   0 for the shared setting, or a connected player index for a personal setting.
 *
 * @return            1 if removed, 0 if the pair is absent from that scope or the request fails.
 * @error             Invalid entity index, invalid or disconnected recipient, or wrong argument count.
 */
native ncl_mat_unbind(entity, const preset[], const material[], recipient = 0);

/**
 * Clears bindings, instance parameters and the transmission setting for the entity. Clearing one player
 * restores the current shared settings.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param recipient   0 to clear both shared and personal settings for everyone, or a connected player index
 *                    to clear only that player's settings.
 *
 * @return            1 on success, including when there was nothing to clear, or 0 on failure.
 * @error             Invalid entity index, invalid or disconnected recipient, or wrong argument count.
 */
native ncl_mat_clear(entity, recipient = 0);

/**
 * Controls whether the server can send an entity with a bound material outside the potentially visible set
 * (PVS). Only ready clients with NCL_FEATURE_MATERIALS_V1 qualify. Set the visual effect parameters
 * separately for the intended recipients.
 *
 * A personal setting overrides the shared setting. A personal request can use an existing shared binding.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param enabled     True to allow transmission outside the PVS, false to restore normal transmission for
 *                    this scope.
 * @param recipient   0 for the shared setting, or a connected player index for a personal setting.
 *
 * @return            1 on success, 0 if enabling without an applicable binding or if the request fails.
 * @error             Invalid entity index, invalid or disconnected recipient, or wrong argument count.
 */
native ncl_mat_through_walls(entity, bool:enabled = true, recipient = 0);

/**
 * Sets an instance scalar for one model texture. The client clamps values to the declared range. Choice
 * parameters require integer indices passed as Float: values. A personal value takes precedence over the
 * same shared texture/name key. The complete key, including the slash, must fit in 189 bytes.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param texture     Exact texture name from the model, for example glock_slide.bmp.
 * @param name        Instance parameter declared by the material program, for example uWear.
 * @param value       Finite value in the declared units. For uWear, 0.0 is untouched and 1.0 is fully worn.
 * @param recipient   0 for the shared setting, or a connected player index for a personal setting.
 *
 * @return            1 if stored, 0 for a nonfinite value, an oversized key or another rejected update.
 * @error             Invalid entity index or recipient, wrong argument count, or empty texture or parameter
 *                    name.
 */
native ncl_mat_param(entity, const texture[], const name[], Float:value, recipient = 0);

/**
 * Sets an instance scalar on every material of this entity that declares the parameter. Uses the same value
 * rules as ncl_mat_param(). A personal value overrides the shared value with the same unscoped name.
 *
 * @param entity      Index of an existing entity other than the world.
 * @param name        Instance parameter name, 1 to 189 bytes.
 * @param value       Finite Float: value in the declared units.
 * @param recipient   0 for the shared setting, or a connected player index for a personal setting.
 *
 * @return            1 if stored, 0 for a nonfinite value, an oversized name or another rejected update.
 * @error             Invalid entity index or recipient, wrong argument count, or empty parameter name.
 */
native ncl_mat_param_all(entity, const name[], Float:value, recipient = 0);

// Apply a change to every connected recipient and the defaults for late joiners.
// A team or observer mode change restores the current defaults for that recipient.
// The module sends updates after the first frame when the API is ready and the client
// reports advanced_radar_v1. Check NCL_FEATURE_ADVANCED_RADAR_V1 for support.
#define NCL_RADAR_ALL 0

// Per recipient, across both layers. The cover and unused ID reservations do not count.
#define NCL_RADAR_MAX_SPRITES 64

#define NCL_RADAR_PLAY_LOOP 0
#define NCL_RADAR_PLAY_ONCE 1
#define NCL_RADAR_PLAY_ONCE_HIDE 2

#define NCL_RADAR_FOLLOW_NONE 0
#define NCL_RADAR_FOLLOW_POSITION 1
#define NCL_RADAR_FOLLOW_ANGLES 2
#define NCL_RADAR_FOLLOW_BOTH 3

#define NCL_RADAR_COLOR_SELF 0
#define NCL_RADAR_COLOR_T 1
#define NCL_RADAR_COLOR_CT 2

#define NCL_RADAR_NAMES_LOCAL 0
#define NCL_RADAR_NAMES_HIDE 1
#define NCL_RADAR_NAMES_SHOW 2

#define NCL_RADAR_SIGNAL_NORMAL 0
#define NCL_RADAR_SIGNAL_NO_PLAYERS 1
#define NCL_RADAR_SIGNAL_INTERFERENCE 2

#define NCL_RADAR_UNITS_WORLD 0
#define NCL_RADAR_UNITS_RELATIVE 1
#define NCL_RADAR_LAYER_BELOW 0
#define NCL_RADAR_LAYER_ABOVE 1

/**
 * Sets the general name policy and limits the visible map width. Equal positive bounds fix the width.
 * Individual player name rules take precedence. Use NCL_RADAR_ALL to update all current recipients and the
 * defaults for late joiners. See docs/radar.md for examples.
 *
 * @param index      Connected player index or NCL_RADAR_ALL.
 * @param names      NCL_RADAR_NAMES_LOCAL keeps the player's setting. Use NCL_RADAR_NAMES_HIDE or
 *                   NCL_RADAR_NAMES_SHOW to override it.
 * @param min_span   Minimum width in world units, or 0.0 for no lower bound.
 * @param max_span   Maximum width in world units, or 0.0 for no upper bound. A positive maximum must be at
 *                   least min_span.
 *
 * @return           True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_policy(index, names, Float:min_span = 0.0, Float:max_span = 0.0);

/**
 * Sets the radar signal. Both loss modes keep the team border and suppress additional player positions. A
 * round restart preserves the signal setting.
 *
 * @param index       Connected player index or NCL_RADAR_ALL.
 * @param mode        NCL_RADAR_SIGNAL_NORMAL to restore the radar, NCL_RADAR_SIGNAL_NO_PLAYERS to hide
 *                    players or NCL_RADAR_SIGNAL_INTERFERENCE to show animated interference.
 * @param show_self   True to keep the living recipient's own marker during signal loss. Ignored for
 *                    spectators and normal signal.
 *
 * @return            True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_signal(index, mode, bool:show_self = false);

/**
 * Overrides a player's marker color without revealing the player. This color takes precedence over self and
 * team colors. Connecting or disconnecting a player in the target slot clears this color.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Target slot from 1 to MaxClients. The slot may be empty.
 * @param red      Red component from 0 to 255.
 * @param green    Green component from 0 to 255.
 * @param blue     Blue component from 0 to 255.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_player_color(index, player, red, green, blue);

/**
 * Removes an individual color override. The marker uses the applicable self or team color again.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Target slot from 1 to MaxClients. The slot may be empty.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_clear_player_color(index, player);

/**
 * Overrides a marker category. The self color applies to the followed player or free camera when spectating.
 * Individual color overrides still take precedence.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param team     NCL_RADAR_COLOR_SELF, NCL_RADAR_COLOR_T or NCL_RADAR_COLOR_CT.
 * @param red      Red component from 0 to 255.
 * @param green    Green component from 0 to 255.
 * @param blue     Blue component from 0 to 255.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_team_color(index, team, red, green, blue);

/**
 * Restores the default color for a marker category. Individual overrides remain in effect.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param team     NCL_RADAR_COLOR_SELF, NCL_RADAR_COLOR_T or NCL_RADAR_COLOR_CT.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_clear_team_color(index, team);

/**
 * Controls visibility of living opponents, including outside the potentially visible set (PVS). Individual
 * player rules take precedence. Signal loss and an opaque cover suspend additional position updates.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param show     True to reveal opponents, false to restore normal visibility rules.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_enemies(index, bool:show);

/**
 * Overrides general visibility for one player. The recipient and the current spectator target still follow
 * the self-marker rules. Signal loss and an opaque cover still apply. Individual rules expire when the
 * marked player disconnects.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Connected player whose marker is affected.
 * @param show     True to reveal the living player even outside the PVS, false to hide the marker, trail and
 *                 death marker.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_player_visibility(index, player, bool:show);

/**
 * Restores general marker visibility for one player without changing the name rule.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Connected player whose marker is affected.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_clear_player_visibility(index, player);

/**
 * Controls whether a visible marker inside the map shows a name. This rule overrides ncl_radar_set_policy()
 * without revealing the player or sending a position. Self markers have no name. Individual rules expire
 * when the marked player disconnects.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Connected player whose marker is affected.
 * @param show     True to show the player's name, false to hide it.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_player_name_visibility(index, player, bool:show);

/**
 * Restores the general name policy for one player without changing marker visibility.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param player   Connected player whose marker is affected.
 *
 * @return         True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_clear_player_name_visibility(index, player);

/**
 * Adds or replaces a site. The first server site replaces the local list. Each recipient can have up to
 * eight sites.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param id       Positive site ID. Reuse an ID to update that site.
 * @param origin   Finite world coordinates in X, Y, Z order.
 * @param label    UTF-8 label up to 96 bytes. An empty string draws a dot.
 *
 * @return         True if accepted, false for invalid arguments or if any recipient would exceed eight
 *                 sites. A failed broadcast changes no lists.
 */
native bool:ncl_radar_set_site(index, id, const Float:origin[3], const label[] = "");

/**
 * Removes all server-defined sites for the selected recipients.
 *
 * @param index           Connected player index or NCL_RADAR_ALL.
 * @param restore_local   True to show local sites again, false to leave the site list empty.
 *
 * @return                True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_clear_sites(index, bool:restore_local = false);

/**
 * Reserves a positive sprite ID for the calling plugin until the map changes. Allocate once per logical
 * sprite and reuse the ID across recipients and after removal. Only the owner can set or remove a reserved
 * ID. Reservations survive radar resets and do not consume display slots.
 *
 * @return         Reserved sprite ID, or 0 when no IDs remain.
 */
native ncl_radar_alloc_sprite_id();

/**
 * Adds or replaces one of up to NCL_RADAR_MAX_SPRITES sprites per recipient. Use ncl_upload_file() in
 * plugin_precache() for custom sprites. Reassigning an ID restarts playback. A hidden one-shot sprite still
 * occupies its slot until removal, replacement, expiration or reset.
 *
 * Following an entity sends its position, yaw or both even outside the PVS. Removing the entity also removes
 * the sprite.
 *
 * @param index         Connected player index or NCL_RADAR_ALL.
 * @param id            Positive sprite ID. Prefer an ID from ncl_radar_alloc_sprite_id().
 * @param asset         Key for sprites/<asset>.spr, up to 51 characters. Use a-z, 0-9, _, -, . and / with no
 *                      empty components or consecutive dots.
 * @param origin        Finite world coordinates in X, Y, Z order. Following position replaces these
 *                      coordinates.
 * @param units         NCL_RADAR_UNITS_WORLD for world units or NCL_RADAR_UNITS_RELATIVE for fractions of
 *                      the radar width.
 * @param width         Finite positive width in the selected units.
 * @param height        Finite positive height in the selected units.
 * @param layer         NCL_RADAR_LAYER_BELOW to draw under player markers or NCL_RADAR_LAYER_ABOVE to draw
 *                      over them.
 * @param priority      Drawing order within the layer, from -32768 to 32767. Lower values draw first.
 * @param round_only    True to expire at the next round restart.
 * @param fps           Finite frames per second. Use a positive rate for animation or 0.0 with
 *                      NCL_RADAR_PLAY_LOOP for a static frame.
 * @param frame         Zero-based frame from 0 to 65535. Must be 0 when fps is positive.
 * @param entity        Entity to follow. Use 0 with NCL_RADAR_FOLLOW_NONE, otherwise a valid positive entity
 *                      index.
 * @param follow        NCL_RADAR_FOLLOW_NONE for a fixed sprite, NCL_RADAR_FOLLOW_POSITION for position,
 *                      NCL_RADAR_FOLLOW_ANGLES for yaw at the given origin or NCL_RADAR_FOLLOW_BOTH for
 *                      both.
 * @param pin_to_edge   True to place the center of an offscreen sprite on the radar rim.
 * @param pin_scale     Finite positive multiplier for both dimensions while pinned to the rim.
 * @param playback      NCL_RADAR_PLAY_LOOP repeats, NCL_RADAR_PLAY_ONCE holds the last frame and
 *                      NCL_RADAR_PLAY_ONCE_HIDE hides the sprite after one pass. Both one-shot modes require
 *                      positive fps.
 *
 * @return              True if accepted. Returns false for invalid arguments, an ID reserved by another
 *                      plugin or a new ID exceeding any recipient's limit. A failed broadcast changes no
 *                      lists.
 */
native bool:ncl_radar_set_sprite(
    index,
    id,
    const asset[],
    const Float:origin[3],
    units,
    Float:width,
    Float:height,
    layer = NCL_RADAR_LAYER_BELOW,
    priority = 0,
    bool:round_only = false,
    Float:fps = 10.0,
    frame = 0,
    entity = 0,
    follow = NCL_RADAR_FOLLOW_NONE,
    bool:pin_to_edge = false,
    Float:pin_scale = 1.0,
    playback = NCL_RADAR_PLAY_LOOP
);

/**
 * Removes a sprite if present. Its ID remains reserved if allocated by the plugin.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 * @param id       Positive sprite ID, either unreserved or reserved by this plugin.
 *
 * @return         True if accepted, even when absent. False for an invalid recipient, invalid ID or another
 *                 plugin's reservation.
 */
native bool:ncl_radar_remove_sprite(index, id);

/**
 * Overlays the radar with a color and an optional sprite. An opaque fill suspends additional player position
 * updates. Hiding the sprite after one pass leaves the fill and border settings in effect. The cover does
 * not count toward NCL_RADAR_MAX_SPRITES.
 *
 * @param index         Connected player index or NCL_RADAR_ALL.
 * @param red           Red component from 0 to 255.
 * @param green         Green component from 0 to 255.
 * @param blue          Blue component from 0 to 255.
 * @param asset         Sprite key as in ncl_radar_set_sprite(), or an empty string for a plain fill. Without
 *                      a sprite, leave frame and playback at their defaults.
 * @param round_only    True to expire at the next round restart.
 * @param keep_border   True to keep the team border visible.
 * @param alpha         Fill opacity from 0 (transparent) to 255 (opaque). The sprite uses its own
 *                      transparency.
 * @param fps           Finite frames per second. Use a positive rate for animation or 0.0 with
 *                      NCL_RADAR_PLAY_LOOP for a static frame.
 * @param frame         Zero-based frame from 0 to 65535. Must be 0 when fps is positive.
 * @param playback      NCL_RADAR_PLAY_LOOP repeats, NCL_RADAR_PLAY_ONCE holds the last frame and
 *                      NCL_RADAR_PLAY_ONCE_HIDE hides the sprite after one pass. Both one-shot modes require
 *                      positive fps.
 *
 * @return              True if accepted, false for an invalid recipient or argument.
 */
native bool:ncl_radar_set_cover(
    index,
    red,
    green,
    blue,
    const asset[] = "",
    bool:round_only = false,
    bool:keep_border = false,
    alpha = 255,
    Float:fps = 10.0,
    frame = 0,
    playback = NCL_RADAR_PLAY_LOOP
);

/**
 * Removes the fill and cover sprite, revealing the current radar state.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 *
 * @return         True if accepted, false for an invalid recipient.
 */
native bool:ncl_radar_clear_cover(index);

/**
 * Restores normal signal, local settings, local sites and default colors. Removes all visibility overrides,
 * sprites from all plugins and the cover. Sprite ID reservations persist until the map changes.
 *
 * @param index    Connected player index or NCL_RADAR_ALL.
 *
 * @return         True if accepted, false for an invalid recipient.
 */
native bool:ncl_radar_reset(index);
