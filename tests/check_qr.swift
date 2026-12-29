import Foundation
import CoreImage

// Decode only synthetic pairing fixtures made by test-ui.sh.
let expected = "https://192.0.2.123/#0123456789abcdef0123456789abcdef"
let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: nil,
                          options: [CIDetectorAccuracy: CIDetectorAccuracyHigh])
for lang in ["ko","en","ja","zh","es"] {
    let suffix = lang == "ko" ? "" : "-" + lang
    let source = URL(fileURLWithPath: "results/screens/api-qr" + suffix + ".png")
    guard let image = CIImage(contentsOf: source), let detector,
          let code = detector.features(in: image).first as? CIQRCodeFeature,
          code.messageString == expected + (lang == "ko" ? "" : "." + lang) else {
        print("QR decode failed for " + lang)
        exit(1)
    }
}
print("PASS: decoded all five 480x800 registration QR codes and matched the synthetic URLs")
