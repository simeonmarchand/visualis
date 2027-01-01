#pragma once

#include <QString>

#include <atomic>

namespace visualis {

// The words of a simple HTML page, such as a copyright notice, with a line for each paragraph. Leaves out
// the head, scripts, styles and <ul> lists, which are eBible.org's links between pages. The page may be from
// outside, so the time this takes grows only with the page's length. Returns empty once `stop` is true.
// ContentRegion::plainText also reads StyledText with this, so the stage's words depend on it (#639).
QString plainTextOfHtml(const QString &html, const std::atomic_bool *stop = nullptr);

} // namespace visualis
