#include <easylogging++.h>

#include <amxx/api.h>

#include <core/type_conversion.h>

#include "AmxContextGuard.h"
#include "api_access.h"

namespace
{
    cssdk::Edict* EntityOf(const cell* params, int argument_count)
    {
        if (params[0] != argument_count * static_cast<int>(sizeof(cell)))
        {
            LOG(ERROR) << "expected " << argument_count << " material arguments, including recipient";
            return nullptr;
        }

        const cell entity_index = params[1];
        if (entity_index <= 0 || !cssdk::IsValidEntityIndex(entity_index))
        {
            LOG(ERROR) << "invalid entity index " << entity_index;
            return nullptr;
        }

        cssdk::Edict* entity = core::type_conversion::EdictByIndex(entity_index);

        if (entity == nullptr)
        {
            LOG(ERROR) << "no entity with index " << entity_index;
        }

        return entity;
    }
} // namespace

static cell AMX_NATIVE_CALL ncl_mat_bind(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_preset,
        arg_material,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    std::string preset = amx::GetString(amx, params[arg_preset]);
    std::string material = amx::GetString(amx, params[arg_material]);

    if (preset.empty() || material.empty())
    {
        LOG(ERROR) << "a binding needs both a preset and a material name";
        return FALSE;
    }

    return GetMaterialNclEntitySync().Bind(entity, preset, material, params[arg_recipient]) ? TRUE : FALSE;
}

static cell AMX_NATIVE_CALL ncl_mat_unbind(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_preset,
        arg_material,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    std::string preset = amx::GetString(amx, params[arg_preset]);
    std::string material = amx::GetString(amx, params[arg_material]);

    return GetMaterialNclEntitySync().Unbind(entity, preset, material, params[arg_recipient]) ? TRUE : FALSE;
}

static cell AMX_NATIVE_CALL ncl_mat_clear(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    return GetMaterialNclEntitySync().Clear(entity, params[arg_recipient]) ? TRUE : FALSE;
}

static cell AMX_NATIVE_CALL ncl_mat_param(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_texture,
        arg_name,
        arg_value,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    std::string texture = amx::GetString(amx, params[arg_texture]);
    std::string name = amx::GetString(amx, params[arg_name]);

    if (texture.empty() || name.empty())
    {
        LOG(ERROR) << "a scoped parameter needs both a texture and a parameter name";
        return FALSE;
    }

    const float value = amx::CellToFloat(params[arg_value]);
    return GetMaterialNclEntitySync().SetParam(entity, texture, name, value, params[arg_recipient]) ? TRUE : FALSE;
}

static cell AMX_NATIVE_CALL ncl_mat_param_all(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_name,
        arg_value,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    std::string name = amx::GetString(amx, params[arg_name]);

    if (name.empty())
    {
        LOG(ERROR) << "empty parameter name";
        return FALSE;
    }

    const float value = amx::CellToFloat(params[arg_value]);
    return GetMaterialNclEntitySync().SetParam(entity, "", name, value, params[arg_recipient]) ? TRUE : FALSE;
}

static cell AMX_NATIVE_CALL ncl_mat_through_walls(Amx* amx, cell* params)
{
    AmxContextGuard guard(amx);
    enum args_e
    {
        arg_count,
        arg_entity,
        arg_enabled,
        arg_recipient
    };

    cssdk::Edict* entity = EntityOf(params, arg_recipient);

    if (entity == nullptr)
    {
        return FALSE;
    }

    return GetMaterialNclEntitySync().SetThroughWalls(entity, params[arg_enabled] != 0, params[arg_recipient]) ? TRUE : FALSE;
}

static AmxNativeInfo g_Natives[] = {
    {"ncl_mat_through_walls", ncl_mat_through_walls},
    {"ncl_mat_bind", ncl_mat_bind},
    {"ncl_mat_unbind", ncl_mat_unbind},
    {"ncl_mat_clear", ncl_mat_clear},
    {"ncl_mat_param", ncl_mat_param},
    {"ncl_mat_param_all", ncl_mat_param_all},
    {nullptr, nullptr}
};

void AddNatives_Material()
{
    amxx::AddNatives(g_Natives);
}
