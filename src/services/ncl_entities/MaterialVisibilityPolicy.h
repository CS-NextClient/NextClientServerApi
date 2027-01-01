#pragma once

#include <functional>
#include <unordered_map>
#include <vector>

struct MaterialEntityIdentity
{
    int index{};
    int serial{};

    bool operator==(const MaterialEntityIdentity& other) const;
};

class MaterialVisibilityPolicy
{
private:
    struct Selection
    {
        MaterialEntityIdentity source;
        MaterialEntityIdentity destination;
    };

    struct Packing
    {
        MaterialEntityIdentity entity;
        MaterialEntityIdentity host;
        bool compatible{};
    };

    std::unordered_map<int, Selection> selections_;
    std::vector<Packing> packing_;

public:
    bool Enable(MaterialEntityIdentity source, MaterialEntityIdentity destination, bool bound);
    void Disable(int source_index);
    bool is_empty() const;
    bool ContainsSource(int source_index) const;
    bool Update(MaterialEntityIdentity source, MaterialEntityIdentity destination, bool destination_valid = true);
    void BeginPack(MaterialEntityIdentity entity, MaterialEntityIdentity host, bool compatible);
    void EndPack();
    MaterialEntityIdentity get_host() const;
    bool Check(MaterialEntityIdentity entity, MaterialEntityIdentity host, const std::function<bool(int)>& allows_source = {}) const;
    void Clear();
};
