#pragma once

#include "service/service.h"

namespace visualis {

// What an item shows: a filled placeholder is a song, a blank slide, ...
inline bool sameLink(const ServiceItem &a, const ServiceItem &b)
{
    return a.kind == b.kind && a.ref == b.ref && a.arrangement == b.arrangement;
}

inline void takeLink(ServiceItem &to, const ServiceItem &from)
{
    to.kind = from.kind;
    to.ref = from.ref;
    to.arrangement = from.arrangement;
}

} // namespace visualis
