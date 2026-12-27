#include "platform/Symbols.h"

#import <UIKit/UIKit.h>

#include <algorithm>

namespace qdonkey::platform {

QImage systemSymbol(const QString& name, int side)
{
    UIImageSymbolConfiguration* config =
        [UIImageSymbolConfiguration configurationWithPointSize:side * 0.8 weight:UIImageSymbolWeightMedium];
    UIImage* symbol = [[UIImage systemImageNamed:name.toNSString() withConfiguration:config]
        imageWithTintColor:UIColor.blackColor renderingMode:UIImageRenderingModeAlwaysOriginal];
    if (!symbol || symbol.size.width <= 0 || symbol.size.height <= 0)
        return {};

    QImage out(side, side, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(out.bits(), side, side, 8, out.bytesPerLine(), space,
                                             kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
    CGColorSpaceRelease(space);
    if (!ctx)
        return {};
    // UIKit draws from the top left
    CGContextTranslateCTM(ctx, 0, side);
    CGContextScaleCTM(ctx, 1, -1);
    const CGFloat scale = std::min({CGFloat(1), side / symbol.size.width, side / symbol.size.height});
    const CGSize size = CGSizeMake(symbol.size.width * scale, symbol.size.height * scale);
    UIGraphicsPushContext(ctx);
    [symbol drawInRect:CGRectMake((side - size.width) / 2, (side - size.height) / 2, size.width, size.height)];
    UIGraphicsPopContext();
    CGContextRelease(ctx);
    return out;
}

} // namespace qdonkey::platform
