#include "MaterialVisibilityPolicy.h"

bool MaterialEntityIdentity::operator==(const MaterialEntityIdentity& other) const
{
    return index == other.index && serial == other.serial;
}

bool MaterialVisibilityPolicy::Enable(MaterialEntityIdentity source, MaterialEntityIdentity destination, bool bound)
{
    if (!bound)
    {
        return false;
    }

    selections_[source.index] = Selection{source, destination};
    return true;
}

void MaterialVisibilityPolicy::Disable(int source_index)
{
    selections_.erase(source_index);
}

bool MaterialVisibilityPolicy::is_empty() const
{
    return selections_.empty();
}

bool MaterialVisibilityPolicy::ContainsSource(int source_index) const
{
    return selections_.find(source_index) != selections_.end();
}

bool MaterialVisibilityPolicy::Update(MaterialEntityIdentity source, MaterialEntityIdentity destination, bool destination_valid)
{
    auto found = selections_.find(source.index);
    if (found == selections_.end())
    {
        return false;
    }

    if (!destination_valid || !(found->second.source == source))
    {
        selections_.erase(found);
        return false;
    }

    if (found->second.destination.index == destination.index && found->second.destination.serial != destination.serial)
    {
        selections_.erase(found);
        return false;
    }

    found->second.destination = destination;
    return true;
}

void MaterialVisibilityPolicy::BeginPack(MaterialEntityIdentity entity, MaterialEntityIdentity host, bool compatible)
{
    packing_.push_back({entity, host, compatible});
}

void MaterialVisibilityPolicy::EndPack()
{
    if (!packing_.empty())
    {
        packing_.pop_back();
    }
}

MaterialEntityIdentity MaterialVisibilityPolicy::get_host() const
{
    return packing_.empty() ? MaterialEntityIdentity{} : packing_.back().host;
}

bool MaterialVisibilityPolicy::Check(
    MaterialEntityIdentity entity,
    MaterialEntityIdentity host,
    const std::function<bool(int)>& allows_source
) const
{
    if (packing_.empty())
    {
        return false;
    }

    const Packing& current = packing_.back();
    if (!current.compatible || !(current.entity == entity) || !(current.host == host))
    {
        return false;
    }

    for (const auto& item : selections_)
    {
        if (item.second.destination == entity && (!allows_source || allows_source(item.first)))
        {
            return true;
        }
    }

    return false;
}

void MaterialVisibilityPolicy::Clear()
{
    selections_.clear();
    packing_.clear();
}
