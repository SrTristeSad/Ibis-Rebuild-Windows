// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "model.hpp"
#include <rebuild/PaintLimits.h>

namespace paint {
// The pinned UI owns the basic model. This editor must also be able to
// serialize the result of every creation route, including batch imports.
struct ProjectGallery final : Gallery {
    int remaining()const{
        return rebuild::paintLimits::gallerySpace(items.size(),next);
    }
    int add(std::wstring name,bool folder,int w=0,int h=0){
        return remaining()?Gallery::add(std::move(name),folder,w,h):0;
    }
    int duplicate(int id){
        return remaining()?Gallery::duplicate(id):0;
    }
};
}
