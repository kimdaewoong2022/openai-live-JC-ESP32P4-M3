// Build the app icon directly from the same six-bar signal used in the app.
import AppKit

let target = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
for nominal in [16,32,128,256,512] {
    for scale in [1,2] {
        let size = nominal * scale
        let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size,
            bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName:.deviceRGB, bytesPerRow:0, bitsPerPixel:0)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)!
        let transform = NSAffineTransform()
        transform.scale(by: CGFloat(size)/1024)
        transform.concat()
        let base = NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824),xRadius:190,yRadius:190)
        let top = NSColor(deviceRed:0.08,green:0.18,blue:0.32,alpha:1)
        let bottom = NSColor(deviceRed:0.025,green:0.04,blue:0.11,alpha:1)
        NSGradient(starting: bottom, ending: top)!.draw(in:base,angle:85)
        NSColor.white.withAlphaComponent(0.25).setStroke()
        base.lineWidth = 4
        base.stroke()
        for (i,h) in [134,310,480,255,372,190].enumerated() {
            let x = 243 + i*94
            let t = CGFloat(i)/5
            NSColor(deviceRed:0.35 - t*0.13, green:0.98 - t*0.18, blue:0.79 + t*0.21, alpha:1).setFill()
            NSBezierPath(roundedRect:NSRect(x:x,y:512-h/2,width:68,height:h),xRadius:34,yRadius:34).fill()
        }
        NSGraphicsContext.restoreGraphicsState()
        let suffix = scale == 1 ? "" : "@2x"
        let url = target.appendingPathComponent("icon_\(nominal)x\(nominal)\(suffix).png")
        try rep.representation(using:.png,properties:[:])!.write(to:url)
    }
}
