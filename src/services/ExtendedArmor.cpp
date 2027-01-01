#include "ExtendedArmor.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <core/type_conversion.h>
#include <metamod/utils.h>

#include "hud_messages.h"

namespace
{
    constexpr char kName[] = "ncl_armor_v1";
    constexpr int kPayloadSize = sizeof(int32_t) + 1;
    constexpr int kMaxArmor = 99999999;
    constexpr int kStockMax = std::numeric_limits<int16_t>::max();

    int LastBattery(const uint8_t* data, const uint8_t* end, int battery_id)
    {
        int battery = -1;
        while (data < end)
        {
            int id = *data++;
            if (id == battery_id && end - data >= 2)
            {
                battery = data[0] | (data[1] << 8);
                data += 2;
                continue;
            }

            cssdk::SvcMessage service = static_cast<cssdk::SvcMessage>(id);

            // Engine callbacks can append service messages before AMXX forwards Battery.
            if (service == cssdk::SvcMessage::Print || service == cssdk::SvcMessage::CenterPrint || service == cssdk::SvcMessage::StuffText)
            {
                data = std::find(data, end, uint8_t{});
                if (data == end)
                {
                    break;
                }

                ++data;
                continue;
            }

            int size;
            if (service == cssdk::SvcMessage::SetView || service == cssdk::SvcMessage::CrosshairAngle)
            {
                size = 2; // One entity index or two angles.
            }
            else if (service == cssdk::SvcMessage::SoundFade)
            {
                size = 4;
            }
            else if (service == cssdk::SvcMessage::NewUserMsg)
            {
                size = 18; // ID, size and the 16-byte name.
            }
            else if (!metamod::utils::GetUserMsgName(id, &size))
            {
                break;
            }

            if (size == -1 && data < end)
            {
                size = *data++;
            }

            if (size < 0 || end - data < size)
            {
                break;
            }

            data += size;
        }

        return battery;
    }
} // namespace

ExtendedArmor::ExtendedArmor(ServerEventsManager& events, NextClientApi& clients) :
    clients_(clients)
{
    metamod::utils::GetHookTables(&engine_, nullptr, nullptr);
    msg_ex::RegisterUserMessage(kName, kPayloadSize, message_);
    events.on_server_activated().connect(&ExtendedArmor::Activate, this);
    events.on_client_connect_begin().connect(&ExtendedArmor::ResetClient, this);
    events.on_client_disconnected().connect(&ExtendedArmor::ResetClient, this);
    events.on_client_drop_connection().connect(&ExtendedArmor::DropClient, this);
    events.on_message_begin_post().connect(&ExtendedArmor::Begin, this);
    events.on_message_end_post().connect(&ExtendedArmor::End, this);
    events.on_frame().connect(&ExtendedArmor::Retry, this);
    clients.on_client_ready().connect(&ExtendedArmor::ClientReady, this);
}

void ExtendedArmor::Activate(ServerActivatedEvent)
{
    msg_ex::RegisterUserMessage(kName, kPayloadSize, message_);
    battery_id_ = metamod::utils::GetUserMsgId("Battery");
    pending_.fill(0);
    writes_.clear();
    retries_.reset();
}

void ExtendedArmor::ResetClient(ClientId client)
{
    pending_.at(client) = 0;
    retries_.reset(client);
}

void ExtendedArmor::DropClient(ClientDropConnectionEvent event)
{
    ResetClient(event.client_id);
}

void ExtendedArmor::Begin(MessageBeginPostEvent event)
{
    // An AMXX event callback may start another message before the outer MessageEnd post hook runs.
    if (!writes_.empty())
    {
        writes_.push_back({});
    }

    if (!message_.id || event.msg_id != battery_id_ || event.msg_dest != cssdk::MessageType::One || !event.edict)
    {
        return;
    }

    ClientId client = core::type_conversion::IndexOfEntity(event.edict);
    if (client <= 0 || client > cssdk::MAX_CLIENTS || (!pending_[client] && event.edict->vars.armor_value < kStockMax + 1))
    {
        return;
    }

    const cssdk::SizeBuf* channel = hud_messages::GetChannel(client);
    if (channel && channel->data)
    {
        if (writes_.empty())
        {
            writes_.push_back({});
        }

        writes_.back() = {client, channel->cur_size};
    }
}

void ExtendedArmor::End()
{
    if (writes_.empty())
    {
        return;
    }

    auto [client, start] = writes_.back();
    writes_.pop_back();

    if (!client)
    {
        return;
    }

    const cssdk::SizeBuf* channel = hud_messages::GetChannel(client);
    if (!channel || !channel->data || (channel->flags & cssdk::SIZEBUF_OVERFLOWED) || channel->cur_size - start < 3)
    {
        return;
    }

    // AMXX may block Battery or replace its two-byte value. Extend only the update the recipient actually received.
    int received = LastBattery(channel->data + start, channel->data + channel->cur_size, battery_id_);
    if (received < 0)
    {
        return;
    }

    for (BatteryWrite& outer : writes_)
    {
        if (outer.client == client)
        {
            outer.offset = channel->cur_size;
        }
    }

    ResetClient(client);

    double armor = core::type_conversion::EdictByIndex(client)->vars.armor_value;
    if (!(armor >= kStockMax + 1))
    {
        return;
    }

    if (armor <= std::numeric_limits<int>::max() && received != static_cast<uint16_t>(static_cast<int>(armor)))
    {
        return;
    }

    pending_[client] = static_cast<int>(std::min<double>(armor, kMaxArmor));
    if (clients_.IsClientReady(client))
    {
        Send(client);
    }
}

void ExtendedArmor::ClientReady(ClientId client)
{
    if (pending_[client])
    {
        retries_.set(client);
    }
}

void ExtendedArmor::Send(ClientId client)
{
    NextClientVersion version;
    if (!clients_.GetNextClientVersion(client, version) || version < NextClientVersion{2, 6, 0})
    {
        pending_[client] = 0;
        return;
    }

    const cssdk::SizeBuf* channel = hud_messages::GetChannel(client);
    if (!channel || !channel->data || (channel->flags & cssdk::SIZEBUF_OVERFLOWED) ||
        channel->max_size - channel->cur_size < 1 + kPayloadSize || msg_ex::HasPendingUserMessageRegistrations())
    {
        retries_.set(client);
        return;
    }

    cssdk::Edict* recipient = core::type_conversion::EdictByIndex(client);
    int armor = std::exchange(pending_[client], 0);
    bool helmet = hud_messages::HasHelmet(recipient);
    engine_->message_begin(cssdk::MessageType::One, message_.id, nullptr, recipient);
    engine_->write_long(armor);
    engine_->write_byte(helmet);
    engine_->message_end();
}

void ExtendedArmor::Retry()
{
    if (retries_.none())
    {
        return;
    }

    for (ClientId client = 1; client <= cssdk::MAX_CLIENTS; ++client)
    {
        if (retries_.test(client))
        {
            retries_.reset(client);
            Send(client);
        }
    }
}
