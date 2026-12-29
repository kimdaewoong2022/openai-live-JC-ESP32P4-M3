import Foundation
import CoreImage

// Decode only the synthetic pairing fixture made by test-ui.sh.
let source = URL(fileURLWithPath: "results/screens/api-qr.png")
let expected = "https://192.0.2.123/#0123456789abcdef0123456789abcdef"
let detector = CIDetector(ofType: CIDetectorTypeQRCode, context: nil,
                          options: [CIDetectorAccuracy: CIDetectorAccuracyHigh])
guard let image = CIImage(contentsOf: source), let detector,
      let code = detector.features(in: image).first as? CIQRCodeFeature,
      code.messageString == expected else {
    print("QR decode failed")
    exit(1)
}
print("PASS: decoded 480x800 registration QR and matched the synthetic URL")
