// What cards share with the service that shows them. The service fills in the functions; the card
// provider uses them.
#pragma once

#include "card.h"
#include "cardimages.h"

#include <functional>
#include <memory>

namespace glance {

struct CardDesk {
    // The id of the overlay whose content is being made.
    std::function<QString()> overlayId;
    // Hands a reference on the card that is on screen to the bridge, for Home Assistant. The card
    // is dismissed once the bridge accepted it; `failed` is called when it did not.
    std::function<void(const QString &ref, std::function<void()> failed)> select;
    std::shared_ptr<CardPictures> pictures = std::make_shared<CardPictures>();

    // Where the last card was, so that other content for the same overlay can go on there. The service
    // empties it once that overlay is gone or shows something else.
    struct Place {
        QString overlayId;
        Card card;
        CardCursor cursor;
    };
    Place last;
};

} // namespace glance
