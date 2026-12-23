#include "NclmProtocol.h"

#include <optional>
#include <string_view>

#include <easylogging++.h>

#include <amxx/api.h>
#include <core/regamedll_api.h>
#include <core/rehlds_api.h>

#include "nclm_proto.h"
#include "NclmSizeBufWriter.h"

using namespace core;

NclmProtocol::NclmProtocol(ServerEventsManager& server_events_manager)
{
    if (instance_)
    {
        throw std::runtime_error("NclmProtocol instance already exists");
    }

    instance_ = this;

    rehlds_api::HookChains()->HandleNetCommand()->RegisterHook(nclm_proto::HandleNetCommandHandler);

    server_events_manager.on_send_server_info().connect(&NclmProtocol::SendServerInfoHandler, this);
    server_events_manager.on_server_activated().connect(&NclmProtocol::ServerActivatedHandler, this);
    server_events_manager.on_client_connect_begin().connect(&NclmProtocol::ClientConnectBeginHandler, this);
    server_events_manager.on_client_drop_connection().connect(&NclmProtocol::ClientDropConnectionHandler, this);
}

NclmProtocol::~NclmProtocol()
{
    rehlds_api::HookChains()->HandleNetCommand()->UnregisterHook(nclm_proto::HandleNetCommandHandler);

    instance_ = nullptr;
}

sigslot::signal<ClientAuthEvent>& NclmProtocol::on_client_auth()
{
    return on_client_auth_;
}

sigslot::signal<HwidReceivedEvent>& NclmProtocol::on_hwid_received()
{
    return on_hwid_received_;
}

sigslot::signal<PlatformReceivedEvent>& NclmProtocol::on_platform_received()
{
    return on_platform_received_;
}

sigslot::signal<ClientFeaturesEvent>& NclmProtocol::on_client_features()
{
    return on_client_features_;
}

void NclmProtocol::NclMessageHandler(ClientId client, NCLM_C2S opcode, int32_t payload_size)
{
    switch (opcode)
    {
        case NCLM_C2S::VERIFICATION_REQUEST:
            VerificationRequestHandler(client);
            break;

        case NCLM_C2S::VERIFICATION_RESPONSE:
            VerificationChallengeHandler(client);
            break;

        case NCLM_C2S::DECLARE_VERSION_REQUEST:
            DeclareVersionHandler(client);
            break;

        case NCLM_C2S::HARDWARE_ID:
            HardwareIdHandler(client, payload_size);
            break;

        case NCLM_C2S::CLIENT_PLATFORM:
            ClientPlatformHandler(client, payload_size);
            break;

        case NCLM_C2S::SUPPORTED_FEATURES:
            ClientFeaturesHandler(client, payload_size);
            break;
    }
}

void NclmProtocol::VerificationRequestHandler(ClientId client)
{
    std::string rsa_key_version = rehlds_api::Funcs()->msg_read_string();

    if (*rehlds_api::Funcs()->get_msg_bad_read())
    {
        LOG(ERROR) << "badread on " << amxx::GetPlayerName(client);
        return;
    }

    auto it = player_data_.find(client);
    if (it == player_data_.end())
    {
        return;
    }

    VerificationPayload& player_data = it->second.verification;

    if (!player_data.payload.empty())
    {
        return;
    }

    VerificationPayload verification_payload;
    if (verifier_.TryCreateVerificationPayload(client, rsa_key_version, verification_payload))
    {
        player_data = verification_payload;
    }
}

void NclmProtocol::VerificationChallengeHandler(ClientId client)
{
    std::vector<uint8_t> payload;
    payload.assign(NCLM_VERIF_PAYLOAD_SIZE, 0x00);

    std::string client_version = rehlds_api::Funcs()->msg_read_string();
    rehlds_api::Funcs()->msg_read_buf(payload.size(), payload.data());

    if (*rehlds_api::Funcs()->get_msg_bad_read())
    {
        LOG(ERROR) << "badread on " << amxx::GetPlayerName(client);
        return;
    }

    auto it = player_data_.find(client);
    if (it == player_data_.end())
    {
        return;
    }

    const VerificationPayload& verification_payload = it->second.verification;

    if (verification_payload.payload.empty())
    {
        return;
    }

    bool is_verified = verifier_.ValidateReceivedPayload(client, payload, verification_payload);
    if (is_verified)
    {
        on_client_auth_(ClientAuthEvent{client, client_version, true});
    }
}

void NclmProtocol::DeclareVersionHandler(ClientId client)
{
    std::string client_version = rehlds_api::Funcs()->msg_read_string();

    if (*rehlds_api::Funcs()->get_msg_bad_read())
    {
        LOG(ERROR) << "badread on " << amxx::GetPlayerName(client);
        return;
    }

    auto it = player_data_.find(client);

    if (it == player_data_.end())
    {
        return;
    }

    it->second.declared = true;
    on_client_auth_(ClientAuthEvent{client, client_version, false});
}

void NclmProtocol::HardwareIdHandler(ClientId client, int32_t payload_size)
{
    const char* name = amxx::GetPlayerName(client);

    auto it = player_data_.find(client);
    if (it == player_data_.end())
    {
        return;
    }

    const VerificationPayload& verification_payload = it->second.verification;

    if (payload_size <= 0)
    {
        LOG(WARNING) << "Empty HWID payload from " << name;
        on_hwid_received_(HwidReceivedEvent{client, std::string{}, false});
        return;
    }

    if (payload_size != static_cast<int32_t>(NCLM_HWID_SIGNATURE_SIZE))
    {
        LOG(WARNING) << "Unexpected HWID payload size (" << payload_size << ") from " << name;
        on_hwid_received_(HwidReceivedEvent{client, std::string{}, false});
        return;
    }

    std::vector<uint8_t> signature(NCLM_HWID_SIGNATURE_SIZE, 0x00);
    rehlds_api::Funcs()->msg_read_buf(static_cast<int>(signature.size()), signature.data());

    if (*rehlds_api::Funcs()->get_msg_bad_read())
    {
        LOG(ERROR) << "Badread on HWID from " << name;
        return;
    }

    if (verification_payload.payload.empty())
    {
        LOG(WARNING) << "No HWID verification nonce available for " << name;
        on_hwid_received_(HwidReceivedEvent{client, std::string{}, false});
        return;
    }

    std::string hwid;
    bool valid =
        verifier_.TryRecoverHwid(client, verification_payload.preferred_RSA_key_version, signature, verification_payload.payload, hwid);

    if (!valid)
    {
        LOG(WARNING) << "HWID validation failed for " << name;
        on_hwid_received_(HwidReceivedEvent{client, std::string{}, false});
        return;
    }

    LOG(DEBUG) << "HWID received from " << name << " [" << hwid << "]";

    on_hwid_received_(HwidReceivedEvent{client, hwid, true});
}

void NclmProtocol::ClientPlatformHandler(ClientId client, int32_t payload_size)
{
    const char* name = amxx::GetPlayerName(client);

    if (payload_size != static_cast<int32_t>(sizeof(uint8_t)))
    {
        LOG(WARNING) << "Unexpected platform payload size (" << payload_size << ") from " << name;
        return;
    }

    int platform = rehlds_api::Funcs()->msg_read_byte();

    if (*rehlds_api::Funcs()->get_msg_bad_read())
    {
        LOG(ERROR) << "Badread on platform from " << name;
        return;
    }

    if (platform != static_cast<int>(NCLM_PLATFORM::Windows) && platform != static_cast<int>(NCLM_PLATFORM::Linux))
    {
        LOG(WARNING) << "Unknown platform (" << platform << ") from " << name;
        return;
    }

    on_platform_received_(PlatformReceivedEvent{client, static_cast<NCLM_PLATFORM>(platform)});
}

void NclmProtocol::ClientFeaturesHandler(ClientId client, int32_t payload_size)
{
    if (payload_size < 0)
    {
        return;
    }

    const cssdk::SizeBuf* message = rehlds_api::Funcs()->get_net_message();
    const char* data = reinterpret_cast<const char*>(message->data) + *rehlds_api::Funcs()->get_msg_read_count();
    std::optional<ClientFeatures> features = ClientFeatures::Parse(std::string_view(data, payload_size));

    if (features)
    {
        on_client_features_(ClientFeaturesEvent{client, *features});
    }
}

void NclmProtocol::ClientMessageHandler(cssdk::ReHookHandleNetCommand* hookchain, cssdk::IGameClient* client, cssdk::uint8 opcode)
{
    if (opcode != clc_ncl_message)
    {
        hookchain->CallNext(client, opcode);
        return;
    }

    ClientId client_id = client->GetId() + 1;

    int read_count = *rehlds_api::Funcs()->get_msg_read_count();
    int32_t header = rehlds_api::Funcs()->msg_read_long();

    if (header != NCLM_HEADER && header != NCLM_HEADER_OLD)
    {
        // rollback read count
        if (*rehlds_api::Funcs()->get_msg_bad_read() == TRUE)
        {
            *rehlds_api::Funcs()->get_msg_bad_read() = FALSE;
        }
        *rehlds_api::Funcs()->get_msg_read_count() = read_count;

        hookchain->CallNext(client, opcode);
        return;
    }

    if (header == NCLM_HEADER)
    {
        int32_t nclm_message_size = rehlds_api::Funcs()->msg_read_long();
        NCLM_C2S nclm_opcode = (NCLM_C2S)rehlds_api::Funcs()->msg_read_byte();

        if (*rehlds_api::Funcs()->get_msg_bad_read())
        {
            LOG(ERROR) << "badread opcode on " << amxx::GetPlayerName(client_id);
            return;
        }

        // The size starts at the length field and includes the opcode.
        constexpr int kHeaderSize = sizeof(int32_t) + sizeof(uint8_t);
        int start = *rehlds_api::Funcs()->get_msg_read_count() - kHeaderSize;

        if (nclm_message_size < kHeaderSize || nclm_message_size > rehlds_api::Funcs()->get_net_message()->cur_size - start)
        {
            *rehlds_api::Funcs()->get_msg_bad_read() = TRUE;
            return;
        }

        int32_t payload_size = nclm_message_size - kHeaderSize;
        int32_t full_message_size = start + nclm_message_size;

        NclMessageHandler(client_id, nclm_opcode, payload_size);

        int32_t* read_count_ptr = rehlds_api::Funcs()->get_msg_read_count();
        if (*read_count_ptr < full_message_size)
        {
            *read_count_ptr = full_message_size;
        }
    }
    else if (header == NCLM_HEADER_OLD)
    {
        NCLM_C2S nclm_opcode = (NCLM_C2S)rehlds_api::Funcs()->msg_read_byte();

        if (*rehlds_api::Funcs()->get_msg_bad_read())
        {
            LOG(ERROR) << "badread opcode on " << amxx::GetPlayerName(client_id);
            return;
        }

        NclMessageHandler(client_id, nclm_opcode, -1);
    }
}

void NclmProtocol::ServerActivatedHandler(ServerActivatedEvent event)
{
    player_data_.clear();
    for (ClientId i = 1; i <= event.client_max; i++)
    {
        player_data_.try_emplace(i);
    }

    verifier_.ReloadPublicKeys();
}

void NclmProtocol::SendServerInfoHandler(ClientId client)
{
    auto it = player_data_.find(client);
    if (it == player_data_.end())
    {
        return;
    }

    ClientData& data = it->second;
    std::vector<uint8_t>& payload = data.verification.encrypted_payload;

    if (data.declared || !payload.empty())
    {
        data.declared = false;
        SendServerHello(client);
    }

    if (!payload.empty())
    {
        SendVerificationPayload(client, payload);
        payload.clear();
    }
}

void NclmProtocol::ClientConnectBeginHandler(ClientId client)
{
    player_data_[client] = ClientData{};
}

void NclmProtocol::ClientDropConnectionHandler(ClientDropConnectionEvent event)
{
    auto it = player_data_.find(event.client_id);
    if (it == player_data_.end())
    {
        return;
    }

    it->second = ClientData{};
}

void NclmProtocol::SendServerHello(ClientId client)
{
    cssdk::SizeBuf* channel = GetClientReliableChannel(client);
    if (channel == nullptr)
    {
        return;
    }

    NclmSizeBufWriter(channel, 0x140).WriteByte(static_cast<int>(NCLM_S2C::SERVER_HELLO)).WriteString(amxx::MODULE_VERSION).Send();
}

void NclmProtocol::SendVerificationPayload(ClientId client, const std::vector<uint8_t>& payload)
{
    cssdk::SizeBuf* channel = GetClientReliableChannel(client);
    if (channel == nullptr)
    {
        return;
    }

    NclmSizeBufWriter(channel, 0x140).WriteByte(static_cast<int>(NCLM_S2C::VERIFICATION_PAYLOAD)).WriteBuf(payload).Send();
}

cssdk::SizeBuf* NclmProtocol::GetClientReliableChannel(ClientId client)
{
    if (client <= 0 || client > rehlds_api::ServerStatic()->GetMaxClients())
    {
        return nullptr;
    }

    cssdk::IGameClient* cl = rehlds_api::ServerStatic()->GetGameClient(client - 1);
    if (cl == nullptr)
    {
        return nullptr;
    }

    cssdk::INetChan* netchan = cl->GetNetChannel();
    if (netchan == nullptr)
    {
        return nullptr;
    }

    return netchan->GetMessageBuf();
}

NclmProtocol* NclmProtocol::instance_ = nullptr;
