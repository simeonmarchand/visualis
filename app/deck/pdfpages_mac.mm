#include "deck/pdfpages.h"

#include <CoreGraphics/CoreGraphics.h>
#include <Foundation/Foundation.h>

#include <algorithm>

namespace visualis {

struct PdfPages::Document {
    CGPDFDocumentRef pdf = nullptr;
    ~Document() { CGPDFDocumentRelease(pdf); }
};

PdfPages::PdfPages(const QString &path)
{
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:path.toNSString()];
        CGPDFDocumentRef pdf = CGPDFDocumentCreateWithURL((__bridge CFURLRef)url);
        if (!pdf) {
            m_error = QStringLiteral("The PDF couldn't be read.");
            return;
        }
        m_document = std::make_unique<Document>();
        m_document->pdf = pdf;
        // A PDF with only an owner password opens with an empty user password.
        if (CGPDFDocumentIsEncrypted(pdf) && !CGPDFDocumentIsUnlocked(pdf) && !CGPDFDocumentUnlockWithPassword(pdf, "")) {
            m_error = QStringLiteral("The PDF is password-protected.");
            m_document.reset();
        }
    }
}

PdfPages::~PdfPages() = default;

int PdfPages::count() const
{
    return m_document ? int(CGPDFDocumentGetNumberOfPages(m_document->pdf)) : 0;
}

QImage PdfPages::render(int index, QSize size) const
{
    if (!m_document || index < 0 || index >= count() || size.isEmpty())
        return {};
    // CoreGraphics draws into the image's memory as RGBA bytes with premultiplied alpha.
    QImage image(size, QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull())
        return {};
    image.fill(Qt::black);
    @autoreleasepool {
        CGColorSpaceRef rgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(image.bits(), size_t(size.width()), size_t(size.height()), 8,
                                                     size_t(image.bytesPerLine()), rgb,
                                                     uint32_t(kCGImageAlphaPremultipliedLast) | uint32_t(kCGBitmapByteOrder32Big));
        CGColorSpaceRelease(rgb);
        if (!context)
            return {};
        CGPDFPageRef page = CGPDFDocumentGetPage(m_document->pdf, size_t(index) + 1);
        const CGRect box = CGPDFPageGetBoxRect(page, kCGPDFCropBox);
        if (box.size.width > 0 && box.size.height > 0) {
            // /Rotate gives the clockwise rotation, in quarter turns, that makes the page upright.
            const int rotation = (CGPDFPageGetRotationAngle(page) % 360 + 360) % 360;
            const bool sideways = rotation == 90 || rotation == 270;
            const CGFloat width = sideways ? box.size.height : box.size.width;
            const CGFloat height = sideways ? box.size.width : box.size.height;
            const CGFloat scale = std::min(size.width() / width, size.height() / height);
            CGContextTranslateCTM(context, size.width() / 2.0, size.height() / 2.0);
            CGContextScaleCTM(context, scale, scale);
            CGContextRotateCTM(context, -rotation * M_PI / 180);
            CGContextTranslateCTM(context, -CGRectGetMidX(box), -CGRectGetMidY(box));
            CGContextClipToRect(context, box);
            // CoreGraphics draws only the page's content, with no background. PDF viewers show a
            // page on white.
            CGContextSetRGBFillColor(context, 1, 1, 1, 1);
            CGContextFillRect(context, box);
            CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
            CGContextDrawPDFPage(context, page);
        }
        CGContextRelease(context);
    }
    return image;
}

} // namespace visualis
