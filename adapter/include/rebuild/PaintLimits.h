// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstddef>

namespace rebuild::paintLimits {
inline constexpr int galleryItems=10000;
inline constexpr int maxGalleryId=9999999;
inline constexpr int layers=2048;
inline constexpr int maxLayerId=10000000;
inline constexpr int textUnits=100000; // QString UTF-16 code units per object
inline constexpr int panelStroke=16384;

constexpr int gallerySpace(std::size_t count,int nextId){
    if(count>=galleryItems||nextId<1||nextId>maxGalleryId)return 0;
    const int room=galleryItems-int(count);
    const int ids=maxGalleryId-nextId+1;
    return room<ids?room:ids;
}
constexpr bool canAddLayers(std::size_t count,int nextId,std::size_t extra=1){
    return count<=layers&&extra<=layers-count&&nextId>0&&nextId<=maxLayerId&&
           extra<=std::size_t(maxLayerId-nextId+1);
}
}
