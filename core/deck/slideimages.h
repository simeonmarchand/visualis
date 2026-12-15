#pragma once

#include <QString>
#include <QStringList>

namespace visualis {

// A folder of slide images, as PowerPoint's File > Export > PNG, Keynote and Google Slides
// export them (#515). The importer makes it one presentation with one slide per image.
struct SlideImageFolder {
    QStringList images;    // absolute paths, in naturalLess order of their file names
    QStringList skipped;   // the folder's other files, by name, for the import report
};

// Whether the file's extension is PNG or JPEG.
bool isSlideImageFile(const QString &fileName);

// Orders names as Finder does. Runs of digits compare as numbers, so "Slide2" comes before
// "Slide10". Letters compare case-insensitively.
bool naturalLess(const QString &a, const QString &b);

// The slide images directly in `folder`, and the files it skips. Hidden files, such as
// .DS_Store, and subfolders appear in neither list. Reads the folder, so call it off the GUI
// thread.
SlideImageFolder listSlideImages(const QString &folder);

} // namespace visualis
