#include "ExtendedAmmo.h"

#include <cstring>

#include <core/rehlds_api.h>
#include <core/type_conversion.h>
#include <metamod/utils.h>

#include "game_ammo.h"
#include "hud_messages.h"
#include "INextClientAPI.h"

namespace
{
    constexpr char kMessageName[] = "ncl_ammo_v1";
    constexpr int kPayloadSize = static_cast<int>(extended_ammo::Packet{}.size());
    constexpr int kMessageBytes = 1 + kPayloadSize;
} // namespace

ExtendedAmmo::ExtendedAmmo(ServerEventsManager& events, INextClientInfo& clients) :
    clients_(clients)
{
    metamod::utils::GetHookTables(&engine_, nullptr, nullptr);
    msg_ex::RegisterUserMessage(kMessageName, kPayloadSize, message_);
    events.on_server_activated().connect(&ExtendedAmmo::Activate, this);
    events.on_frame().connect(&ExtendedAmmo::Update, this);
    events.on_client_connect_begin().connect(&ExtendedAmmo::ResetClient, this);
    events.on_client_disconnected().connect(&ExtendedAmmo::ResetClient, this);
    events.on_client_drop_connection().connect(&ExtendedAmmo::ClientDropped, this);
    events.on_message_begin_post().connect(&ExtendedAmmo::HudMessage, this);
    events.on_client_putinserver().connect(&ExtendedAmmo::ClientEntered, this);
}

extended_ammo::Recipient* ExtendedAmmo::FindRecipient(ClientId client)
{
    if (client <= 0 || static_cast<size_t>(client) >= recipients_.size())
    {
        return nullptr;
    }

    return &recipients_[client];
}

void ExtendedAmmo::Activate(ServerActivatedEvent event)
{
    msg_ex::RegisterUserMessage(kMessageName, kPayloadSize, message_);
    recipients_.assign(event.client_max + 1, {});
    reset_hud_ = metamod::utils::GetUserMsgId("ResetHUD");
    init_hud_ = metamod::utils::GetUserMsgId("InitHUD");
}

void ExtendedAmmo::HudMessage(MessageBeginPostEvent event)
{
    if (event.msg_id != reset_hud_ && event.msg_id != init_hud_)
    {
        return;
    }

    if (event.msg_dest == cssdk::MessageType::One || event.msg_dest == cssdk::MessageType::OneUnreliable)
    {
        if (event.edict)
        {
            if (auto* recipient = FindRecipient(core::type_conversion::IndexOfEntity(event.edict)))
            {
                recipient->last.reset();
            }
        }
    }
    else if (event.msg_dest == cssdk::MessageType::All || event.msg_dest == cssdk::MessageType::Broadcast)
    {
        for (auto& recipient : recipients_)
        {
            recipient.last.reset();
        }
    }
}

void ExtendedAmmo::ResetClient(ClientId client)
{
    if (auto* recipient = FindRecipient(client))
    {
        *recipient = extended_ammo::Recipient{};
    }
}

void ExtendedAmmo::ClientDropped(ClientDropConnectionEvent event)
{
    ResetClient(event.client_id);
}

void ExtendedAmmo::ClientEntered(ClientId client)
{
    if (auto* recipient = FindRecipient(client))
    {
        recipient->in_server = true;
        recipient->last.reset();
    }
}

extended_ammo::Packet ExtendedAmmo::Sample(ClientId client, const cssdk::Edict* recipient) const
{
    const cssdk::Edict* target =
        recipient->vars.i_user1 == static_cast<int>(cssdk::ObserverMode::InEye) ? extended_ammo::GetObserverTarget(recipient) : nullptr;
    int source = extended_ammo::SelectSource(
        client,
        recipient->vars.i_user1,
        target ? core::type_conversion::IndexOfEntity(target) : 0,
        recipient->vars.i_user2,
        static_cast<int>(recipients_.size()) - 1
    );
    if (source == 0)
    {
        return {};
    }

    const cssdk::Edict* edict = core::type_conversion::EdictByIndex(source);
    if (!cssdk::IsValidEntity(edict) || !cssdk::IsPlayerAlive(edict) ||
        edict->vars.i_user1 != static_cast<int>(cssdk::ObserverMode::None) || (edict->vars.flags & cssdk::FL_DORMANT))
    {
        return {};
    }

    // Built-in bots enter through GameDLL without running the Metamod ClientPutInServer hook.
    if (!recipients_[source].in_server && !(edict->vars.flags & cssdk::FL_FAKE_CLIENT))
    {
        return {};
    }

    extended_ammo::Packet packet = extended_ammo::ReadActiveWeapon(source, edict);
    if (source == client)
    {
        extended_ammo::SetInventory(packet, client, extended_ammo::GetLargeClipMask(edict));
    }

    return packet;
}

bool ExtendedAmmo::SendSnapshot(const cssdk::SizeBuf& channel, cssdk::Edict* recipient, const extended_ammo::Packet& packet) const
{
    if (!channel.data || (channel.flags & cssdk::SIZEBUF_OVERFLOWED) || channel.max_size - channel.cur_size < kMessageBytes)
    {
        return false;
    }

    engine_->message_begin(cssdk::MessageType::One, message_.id, nullptr, recipient);
    for (int offset = 0; offset < 4; ++offset)
    {
        engine_->write_byte(packet[offset]);
    }
    for (int offset = 4; offset < kPayloadSize; offset += 4)
    {
        // The x86 GoldSrc host and the packet both store these four-byte fields in little-endian order.
        int32_t value;
        std::memcpy(&value, packet.data() + offset, sizeof(value));
        engine_->write_long(value);
    }
    engine_->message_end();

    // Metamod plugins may handle the message without writing it to the channel.
    return true;
}

void ExtendedAmmo::Update()
{
    if (!message_.id || !core::rehlds_api::ServerData()->IsActive())
    {
        return;
    }

    std::optional<bool> registrations_pending;
    for (ClientId client = 1; static_cast<size_t>(client) < recipients_.size(); ++client)
    {
        auto& state = recipients_[client];
        if (!state.in_server || !clients_.IsClientReady(client) || !(clients_.GetSupportedFeatures(client) & FEATURE_EXTENDED_AMMO))
        {
            continue;
        }

        cssdk::Edict* recipient = core::type_conversion::EdictByIndex(client);
        if (!cssdk::IsValidEntity(recipient) || (recipient->vars.flags & (cssdk::FL_DORMANT | cssdk::FL_FAKE_CLIENT | cssdk::FL_PROXY)))
        {
            continue;
        }

        extended_ammo::Packet snapshot = Sample(client, recipient);
        if (state.last == snapshot)
        {
            continue;
        }

        const cssdk::SizeBuf* channel = hud_messages::GetChannel(client);
        if (!channel)
        {
            continue;
        }

        // MessageEnd can flush late registrations into every client's reliable buffer before MSG_ONE.
        if (!registrations_pending.has_value())
        {
            registrations_pending = msg_ex::HasPendingUserMessageRegistrations();
        }

        if (!*registrations_pending && SendSnapshot(*channel, recipient, snapshot))
        {
            state.last = snapshot;
        }
    }
}
