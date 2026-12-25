#pragma once

#include "live/liveitem.h"
#include "live/rendereditem.h"

#include <QSet>

namespace visualis {

// One slide to export as a picture (#606). It shows what the audience sees when the slide goes live from there.
struct SlidePicture {
    QString fileName;           // "03-02 Joy - Chorus.png" in a service, "02 Chorus.png" for one item
    QString itemTitle;
    QString groupLabel;
    int itemNumber = 0;         // the item's number in the service, as the printed sheet (#432) counts them; 0 for one item
    int slideNumber = 0;        // 1 for the item's first slide
    Content content;
    BackgroundRef background;   // none: black

    // Names the slide in the export's report, such as "3. Joy, slide 2".
    QString name() const;
};

// The pictures of a service or of one item, in playing order. The names sort in the same order.
struct SlidePictures {
    QString title;              // the service's or the item's, for the export's folder
    QList<SlidePicture> pictures;
    QStringList problems;       // what the pictures leave out though they should show it, for the operator
    QSet<QUuid> uses;           // the library songs and templates that the pictures show
};

// Every slide that can go live in the service. A repeated chorus is included each time it plays. A slide with
// no background of its own uses the service's default, unless it's a lower third. Headers and empty
// placeholders have no pictures.
SlidePictures servicePictures(const Service &service, const QList<RenderedItem> &items);

// Each group of a library song once, in the order that its default arrangement first plays them.
SlidePictures songPictures(const Song &song, const TemplateSet &templates, const QString &ccliLicense);

// The slides of one item that isn't in a service, such as a library presentation.
SlidePictures itemPictures(const LiveItem &live);

} // namespace visualis
