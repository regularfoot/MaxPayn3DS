// Run from installer/home on macOS with Impact installed, then run
// bannertool makebanner -i banner.png -a cue.wav -o banner.bnr
import AppKit
import CoreText

let width = 256, height = 128, samples = 8
func surface(_ scale: Int) -> CGContext {
    CGContext(data: nil, width: width*scale, height: height*scale,
        bitsPerComponent: 8, bytesPerRow: width*scale*4,
        space: CGColorSpace(name: CGColorSpace.sRGB)!,
        bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
}
let canvas = surface(samples)
canvas.scaleBy(x: CGFloat(samples), y: CGFloat(samples))
func color(_ r: Int, _ g: Int, _ b: Int) -> CGColor {
    CGColor(srgbRed: CGFloat(r)/255, green: CGFloat(g)/255, blue: CGFloat(b)/255, alpha: 1)
}
let paper = color(255,244,220), red = color(237,41,36)
let font = CTFontCreateWithName("Impact" as CFString, 120, nil)
precondition(CTFontCopyPostScriptName(font) as String == "Impact")
func title(_ text: String, _ box: CGRect, _ ink: CGColor) {
    let path = CGMutablePath()
    var x: CGFloat = 0
    for var ch in text.utf16 {
        var glyph = CGGlyph()
        precondition(CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1))
        let shape = CTFontCreatePathForGlyph(font, glyph, nil)!
        path.addPath(shape, transform: CGAffineTransform(translationX: x, y: 0))
        x += CTFontGetAdvancesForGlyphs(font, .horizontal, &glyph, nil, 1)
    }
    let b = path.boundingBoxOfPath
    canvas.saveGState()
    canvas.translateBy(x: box.minX, y: box.minY)
    canvas.scaleBy(x: box.width/b.width, y: box.height/b.height)
    canvas.translateBy(x: -b.minX, y: -b.minY)
    canvas.setFillColor(ink)
    canvas.addPath(path)
    canvas.fillPath()
    canvas.restoreGState()
}
// Straight outer runs avoid stair steps even with HOME Menu alpha testing.
canvas.setFillColor(color(16,15,19))
canvas.addPath(CGPath(roundedRect: CGRect(x: 5, y: 18, width: 246, height: 92),
    cornerWidth: 6, cornerHeight: 6, transform: nil))
canvas.fillPath()
title("MAXPAYN", CGRect(x: 16,y: 42,width: 152,height: 56),paper)
title("3DS", CGRect(x: 171,y: 41,width: 68,height: 58),red)
canvas.setFillColor(paper)
canvas.move(to: CGPoint(x: 16,y: 31))
canvas.addQuadCurve(to: CGPoint(x: 29,y: 35),control: CGPoint(x: 21,y: 35))
canvas.addLine(to: CGPoint(x: 32,y: 35))
canvas.addLine(to: CGPoint(x: 32,y: 27))
canvas.addQuadCurve(to: CGPoint(x: 16,y: 31),control: CGPoint(x: 22,y: 26.5))
canvas.fillPath()
canvas.fill(CGRect(x: 33,y: 27,width: 2,height: 8))
canvas.setFillColor(red)
canvas.move(to: CGPoint(x: 37,y: 35))
canvas.addLine(to: CGPoint(x: 240,y: 31))
canvas.addLine(to: CGPoint(x: 37,y: 27))
canvas.fillPath()
// Resolve subpixels before converting the texture to RGBA4444.
let output = surface(1)
output.interpolationQuality = .high
output.draw(canvas.makeImage()!, in: CGRect(x: 0,y: 0,width: width,height: height))
let png = NSBitmapImageRep(cgImage: output.makeImage()!)
try png.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: "banner.png"))
