# Radar controls for AMX Mod X

[Russian version](radar.ru.md) | [Pawn declarations](../addons/amxmodx/scripting/include/next_client_api.inc)

Plugins require the NextClientServerApi module and `#include <next_client_api>`. A plugin can check radar control support with `if (ncl_get_supported_features(playerId) & NCL_FEATURE_ADVANCED_RADAR_V1)`. The module sets the flag when a client advertises `advanced_radar_v1` over NCLM. Only these clients receive `ncl_radar_v1` messages. See [radar support](https://github.com/CS-NextClient/NextClient/blob/main/docs/radar-control.md#radar-support) for the wire format.

The local map can work without server settings. If interference or hiding players affects game balance, the plugin should check all participants before starting the mode. Clients can change their feature list during play. The flag reflects the client's declaration and does not guarantee that the player sees an effect.

## Recipients and lifetime

Pass a connected player's slot as `index`, or `NCL_RADAR_ALL` to change all recipients and the defaults for late joins. A change of team or observer mode restores the current defaults for that player. Changes for one player leave other players and the defaults intact. Map changes clear all state. Set defaults in `plugin_init` and call `ncl_upload_file` for custom sprites in `plugin_precache`.

Mutators return `true` when the module accepts a change. Invalid arguments, an unavailable recipient or exceeding any recipient’s limit reject the entire operation. The module retains settings made with `NCL_RADAR_ALL` before a player connects. Once the player has completed the first frame and the client API is ready, the module sends all settings in a snapshot. It can combine multiple changes in one snapshot. Large snapshots can span several server frames. The client applies each snapshot after receiving all its parts.

Radar keys, material names and weapon replacements share a limit of 2,048 registered strings per recipient. Reuse keys across updates. When the registry is full, the server sends new radar keys directly. If a synchronized entity needs a name the recipient cannot register, the server withdraws that entity’s assignments for that recipient. It can restore them once the entity uses only known names.

| Function after the `ncl_radar_` prefix | Behavior |
|---|---|
| `set_policy(index, names, min_span, max_span)` | Use `NCL_RADAR_NAMES_LOCAL` for the player's choice, `NCL_RADAR_NAMES_HIDE` to hide names or `NCL_RADAR_NAMES_SHOW` to show them. The span is the width of the visible map in world units. Zero removes a bound. Equal positive bounds fix the span. |
| `set_signal(index, mode, show_self)` | `NCL_RADAR_SIGNAL_NORMAL` restores player markers. `NCL_RADAR_SIGNAL_NO_PLAYERS` hides players and shows the no-signal icon. `NCL_RADAR_SIGNAL_INTERFERENCE` shows the icon over animated interference. Both loss modes retain the team border. |
| `set_player_color(index, player, red, green, blue)` | Change the color of a visible player’s marker for this recipient. Each channel is 0–255. This also applies to the recipient’s own marker. Hidden players remain hidden. |
| `clear_player_color(index, player)` | Restore the default marker color. Both color functions accept any player slot from 1 to `MaxClients`, including an empty slot. Connecting or disconnecting a player in that slot clears the override for all recipients. |
| `set_team_color(index, team, red, green, blue)` | Select `NCL_RADAR_COLOR_T`, `NCL_RADAR_COLOR_CT` or `NCL_RADAR_COLOR_SELF` to set the corresponding marker color. |
| `clear_team_color(index, team)` | Restore the default category color. |
| `set_enemies(index, show)` | Use `.show = true` to reveal living opponents even outside the potentially visible set (PVS). Use `.show = false` to restore normal visibility for players without an individual marker rule. |
| `set_player_visibility(index, player, show)` | Use `.show = true` to reveal a specific living player, including a teammate or opponent outside the PVS. Use `.show = false` to hide their marker. |
| `clear_player_visibility(index, player)` | Remove the individual marker rule and restore general visibility rules for this player. |
| `set_player_name_visibility(index, player, show)` | Use `.show = true` to show the name on the specified player's visible marker inside the map view, or `.show = false` to hide the name. |
| `clear_player_name_visibility(index, player)` | Remove the individual name rule and restore the general name setting for this player. |
| `set_site(index, id, origin, label)` | Adds or replaces a site. The first site replaces the local list. Up to 8 sites. A UTF-8 label can use up to 96 bytes. Passing `""` instead of `"B"` shows a small gold disc at the same position. |
| `clear_sites(index, restore_local)` | Clears all sites. Pass true to restore local sites. |
| `alloc_sprite_id()` | Reserves a free positive sprite ID for the calling plugin until the map changes. Returns 0 if all IDs are taken. |
| `set_sprite(index, id, asset, origin, units, width, height, layer, priority, round_only, fps, frame, entity, follow, pin_to_edge, pin_scale, playback)` | Adds or replaces one of up to 64 sprites. Use `NCL_RADAR_UNITS_WORLD` for map units or `NCL_RADAR_UNITS_RELATIVE` for fractions of the radar width (the diameter for a circular radar). `NCL_RADAR_LAYER_BELOW` draws below markers and `NCL_RADAR_LAYER_ABOVE` above them. Priority ranges from -32768 to 32767, lowest first. |
| `remove_sprite(index, id)` | Removes the sprite if present. |
| `set_cover(index, red, green, blue, asset, round_only, keep_border, alpha, fps, frame, playback)` | Overlay the radar with an RGB color and an optional sprite. Alpha controls only the fill, from transparent (0) to opaque (255, default). Use `.keep_border = true` to keep the team border. |
| `clear_cover(index)` | Reveals the current radar state. |
| `reset(index)` | Restore normal signal, default colors, local settings and sites. Remove individual visibility rules, all server sprites and the cover. |

## Local marker and fill

Signal loss hides all players by default. Pass `.show_self = true` to show the living recipient’s marker at their map position or in the center of the interference. Spectators do not see it. Rounds and zoom changes preserve the signal state. Restore it with `NCL_RADAR_SIGNAL_NORMAL`.

The cover overlays the map or interference. At `.alpha = 128` the underlying layer remains visible through the tint. The `.spr` file controls sprite transparency. Each call below illustrates a separate action.

```pawn
ncl_radar_set_player_color(
    playerId,
    playerId,
    255,
    208,
    36
);

ncl_radar_set_signal(
    playerId,
    NCL_RADAR_SIGNAL_NO_PLAYERS,
    .show_self = true
);

ncl_radar_set_signal(
    playerId,
    NCL_RADAR_SIGNAL_INTERFERENCE,
    .show_self = true
);

ncl_radar_set_cover(
    playerId,
    25,
    61,
    95,
    .keep_border = true,
    .alpha = 128
);

ncl_radar_clear_cover(
    playerId
);

ncl_radar_set_signal(
    playerId,
    NCL_RADAR_SIGNAL_NORMAL
);

ncl_radar_clear_player_color(
    playerId,
    playerId
);
```

## Colors and player visibility

An individual color overrides the self or team color. The self color applies to the followed player or free camera in spectator mode. The team border keeps its color.

Enemy visibility follows normal rules by default. When enabled, the server sends living opponents' slots and positions to the recipient. Spectators following a player see that player's opponents. A free camera with no team sees both teams. Individual marker rules take precedence over general visibility, including `ncl_radar_set_enemies(index, .show = false)`. Hiding a player also removes their normal marker, trail, last known position and death marker from the advanced radar. A recipient's own marker and the current spectated player's marker are governed by the self-marker rules.

Individual name rules override the name mode in `ncl_radar_set_policy`. A name can appear only on a visible marker within the map view. The name rule does not provide player positions. The recipient's own marker and the currently followed player's marker have no name.

For all four individual visibility functions, `player` is the slot of one connected player. Using `NCL_RADAR_ALL` as `index` sets the rule for every recipient, including players who join later. A subsequent call with a single recipient's slot replaces their rule for the same player's marker or name. The corresponding `clear_*` call removes that recipient's individual rule entirely, including after a replacement. General marker visibility or the general name mode takes effect.

Like individual colors, these rules are cleared for all recipients and defaults when the specified player disconnects. The presence of an individual marker or name rule temporarily activates the advanced radar even if the recipient selected the classic radar. Signal loss and opaque fills suspend delivery of the additional player positions.

```pawn
ncl_radar_set_team_color(
    playerId,
    NCL_RADAR_COLOR_SELF,
    255,
    208,
    36
);

ncl_radar_set_team_color(
    playerId,
    NCL_RADAR_COLOR_T,
    255,
    98,
    68
);

ncl_radar_set_team_color(
    playerId,
    NCL_RADAR_COLOR_CT,
    80,
    194,
    255
);

ncl_radar_set_enemies(
    playerId,
    .show = true
);

ncl_radar_set_enemies(
    playerId,
    .show = false
);

ncl_radar_clear_team_color(
    playerId,
    NCL_RADAR_COLOR_T
);
```

In this example, recipient `playerId` sees the opponent's marker, and the teammate's marker is hidden. The call with `NCL_RADAR_ALL` allows the opponent's name for all recipients. The next call hides the name for recipient `playerId`. After `ncl_radar_clear_player_name_visibility`, the name remains hidden for `playerId` because the general mode is `NCL_RADAR_NAMES_HIDE`. The last call restores general visibility rules for the opponent's marker. The `playerId`, `opponentId` and `teammateId` variables hold connected players' slots.

```pawn
ncl_radar_set_enemies(
    playerId,
    .show = false
);

ncl_radar_set_policy(
    playerId,
    NCL_RADAR_NAMES_HIDE
);

ncl_radar_set_player_visibility(
    playerId,
    opponentId,
    .show = true
);

ncl_radar_set_player_visibility(
    playerId,
    teammateId,
    .show = false
);

ncl_radar_set_player_name_visibility(
    NCL_RADAR_ALL,
    opponentId,
    .show = true
);

ncl_radar_set_player_name_visibility(
    playerId,
    opponentId,
    .show = false
);

ncl_radar_clear_player_name_visibility(
    playerId,
    opponentId
);

ncl_radar_clear_player_visibility(
    playerId,
    opponentId
);
```

## Sprites and animation

A plugin allocates an ID once in `plugin_init` and reuses it across recipients. Only that plugin can use `ncl_radar_set_sprite` or `ncl_radar_remove_sprite` with this ID. Any plugin can call `ncl_radar_reset` to remove all sprites for the selected recipients. Removing a sprite, resetting the radar or starting a round preserves the reservation. A reservation does not count toward the limit of 64 sprites per recipient.

Use positive integer IDs, finite `Float:` values and positive sprite dimensions. The origin is a three-element `Float:` array. Use the key for `sprites/<asset>.spr`, up to 51 characters from `a-z`, `0-9`, `_`, `-`, `.` and `/`. Use nonempty directory names and avoid `..`. Stock sprites are available immediately. Deliver custom files with `ncl_upload_file` in `plugin_precache` without using server model slots. A round-only sprite or cover expires at the next round restart. Otherwise it lasts until changed or the map ends.

In `plugin_precache`, the first argument of `ncl_upload_file` is the client path and the second is the source file on the server. Both paths are relative to `cstrike/`. For example, `ncl_upload_file("sprites/radar/sample.spr", "sprites/test_nextclient/radar640.spr")` makes the sprite available as `radar/sample` without using a model slot.

The module sends the file list for `ncl_upload_file` only to clients that report NextClient 2.4.0 or later. A client that reports an earlier version and advertises `advanced_radar_v1` receives radar commands and can use sprites already installed locally.

Both sprite functions loop multi-frame files at 10 frames per second by default. Set `.fps` to a positive speed or use `.fps = 0.0` with `.frame` from 0 to 65535 to hold a zero-based frame. Missing frames fall back to frame zero. A nonzero frame with a positive rate is invalid. Frame groups use their embedded timing.

The default `.playback` mode is `NCL_RADAR_PLAY_LOOP`. With a positive rate, `NCL_RADAR_PLAY_ONCE` holds the last frame and `NCL_RADAR_PLAY_ONCE_HIDE` hides the sprite after one pass. The fill and border remain visible. Reassigning the sprite restarts playback. Entity motion preserves progress. A hidden sprite still occupies its slot until removed, replaced or reset.

## Following entities

Pass the entity index in `.entity`. The server samples position and yaw up to ten times per second, including outside the PVS. It sends only the selected components. Removing the entity removes the sprite, even if another entity takes its index.

| `.follow` | Position and orientation |
|---|---|
| `NCL_RADAR_FOLLOW_NONE` | Keep `origin` and leave `.entity = 0`. |
| `NCL_RADAR_FOLLOW_POSITION` | Follow the entity position with the orientation defined by the units. |
| `NCL_RADAR_FOLLOW_ANGLES` | Keep `origin` and follow entity yaw. |
| `NCL_RADAR_FOLLOW_BOTH` | Follow both position and yaw. |

With `.pin_to_edge = true`, the client places the center of an offscreen sprite on the circular or square rim. The entire sprite stays visible, including the part outside the radar. The positive finite multiplier `.pin_scale` defaults to 1.0. The sample below scales both dimensions to 60% only while pinned. The example uses the third frame of an arrow at a fixed point and follows the yaw of `target`.

```pawn
#include <amxmodx>
#include <next_client_api>

new g_ArrowId;

public plugin_precache() {
    ncl_upload_file(
        "sprites/radar/arrow.spr",
        "sprites/radar/arrow.spr"
    );
}

public plugin_init() {
    g_ArrowId = ncl_radar_alloc_sprite_id();
    new effectId = ncl_radar_alloc_sprite_id();
    if (!g_ArrowId || !effectId) {
        set_fail_state(
            "No free radar sprite IDs"
        );
        return;
    }

    new Float:origin[3] = {128.0, 256.0, 32.0};
    ncl_radar_set_policy(
        NCL_RADAR_ALL,
        NCL_RADAR_NAMES_HIDE,
        .max_span = 2048.0
    );

    ncl_radar_set_site(
        NCL_RADAR_ALL,
        1,
        origin,
        "B"
    );

    ncl_radar_set_sprite(
        NCL_RADAR_ALL,
        effectId,
        "zerogxplode",
        origin,
        NCL_RADAR_UNITS_RELATIVE,
        0.3,
        0.3,
        NCL_RADAR_LAYER_ABOVE,
        .fps = 10.0
    );
}

public show_arrow(
    playerId,
    target
) {
    new Float:origin[3] = {128.0, 256.0, 32.0};
    ncl_radar_set_sprite(
        playerId,
        g_ArrowId,
        "radar/arrow",
        origin,
        NCL_RADAR_UNITS_RELATIVE,
        0.1,
        0.1,
        .fps = 0.0,
        .frame = 2,
        .entity = target,
        .follow = NCL_RADAR_FOLLOW_ANGLES,
        .pin_to_edge = true,
        .pin_scale = 0.6
    );
}
```
