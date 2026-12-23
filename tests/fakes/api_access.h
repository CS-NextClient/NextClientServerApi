#pragma once

#include "services/ncl_entities/MaterialEntitySync.h"

namespace radar
{
    class Radar;
}

MaterialEntitySync& GetMaterialNclEntitySync();
radar::Radar& GetRadar();
