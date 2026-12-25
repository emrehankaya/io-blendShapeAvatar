import ImageIO
import SwiftUI
import UIKit

/// Shared look of the app's screens: spacing, the two button styles, small helpers.
enum Theme {
    static let corner: CGFloat = 20
    /// Under a button or a label that lies on the avatar or the camera's picture. A plain colour, not a Material: a blur is worked out
    /// anew from the moving picture sixty times a second, and that took the graphics chip's time from the avatar, which then lost up to
    /// 14 pictures a second (iPhone 16, 25 Dec 2026).
    static let overPicture = Color(white: 0.16).opacity(0.62)
    static let smallCorner: CGFloat = 12
    static let gutter: CGFloat = 20
    /// The one colour that means "this is right" during capture.
    static let good = Color(red: 0.36, green: 0.79, blue: 0.65)
    static let caution = Color(red: 0.98, green: 0.78, blue: 0.46)
    // The cards' colours, as in the Mac app.
    static let accent = Color(red: 0.25, green: 0.62, blue: 0.95)
    static let warn = Color(red: 0.96, green: 0.66, blue: 0.22)
}

/// The main action of a screen: filled, full width.
struct PrimaryButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.headline)
            .frame(maxWidth: .infinity, minHeight: 52)
            .foregroundStyle(Color(.systemBackground))
            .background(Color.primary.opacity(enabled ? (configuration.isPressed ? 0.75 : 1) : 0.3), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            .scaleEffect(configuration.isPressed ? 0.98 : 1)
            .animation(.easeOut(duration: 0.12), value: configuration.isPressed)
    }
}

/// Everything else: outlined, full width.
struct SecondaryButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var enabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .font(.headline)
            .frame(maxWidth: .infinity, minHeight: 52)
            .foregroundStyle(Color.primary.opacity(enabled ? 1 : 0.35))
            .background(Color.primary.opacity(configuration.isPressed ? 0.12 : 0.06), in: RoundedRectangle(cornerRadius: 16, style: .continuous))
            .scaleEffect(configuration.isPressed ? 0.98 : 1)
            .animation(.easeOut(duration: 0.12), value: configuration.isPressed)
    }
}

/// A small rounded label on top of a picture (camera, avatar).
struct OverlayChip: View {
    let text: String
    var systemImage: String? = nil
    var tint: Color = .white
    var filled = false
    /// For several side by side on a narrow screen (the four scenes on an iPhone 13).
    var compact = false

    var body: some View {
        HStack(spacing: 6) {
            if let systemImage { Image(systemName: systemImage) }
            Text(text)
        }
        .lineLimit(1).fixedSize()
        .font((compact ? Font.footnote : .subheadline).weight(.medium))
        .padding(.horizontal, compact ? 10 : 14).padding(.vertical, 8)
        .foregroundStyle(filled ? Color.black : tint)
        .background {
            if filled { Capsule().fill(Color.white) } else { Capsule().fill(Theme.overPicture) }
        }
    }
}

enum Format {
    /// "Bugün 10:10", "Dün 18:47", "3 Aralık 18:47".
    static func day(_ date: Date) -> String {
        let calendar = Calendar.current
        let time = DateFormatter()
        time.locale = Locale(identifier: "tr_TR")
        time.dateFormat = "HH:mm"
        if calendar.isDateInToday(date) { return "Bugün " + time.string(from: date) }
        if calendar.isDateInYesterday(date) { return "Dün " + time.string(from: date) }
        let day = DateFormatter()
        day.locale = Locale(identifier: "tr_TR")
        day.dateFormat = "d MMMM HH:mm"
        return day.string(from: date)
    }

    /// "0:03".
    static func clock(_ seconds: Double) -> String {
        let s = max(Int(seconds.rounded(.down)), 0)
        return "\(s / 60):" + String(format: "%02d", s % 60)
    }

    /// "0,8 sn".
    static func seconds(_ value: Double) -> String {
        String(format: "%.1f sn", value).replacingOccurrences(of: ".", with: ",")
    }

    /// A clip's file name as something to read: "01_Chirp3-HD-Leda" -> "Chirp3 HD Leda".
    static func clipName(_ raw: String) -> String {
        var name = raw
        while let first = name.first, first.isNumber || first == "_" || first == "-" { name.removeFirst() }
        name = name.replacingOccurrences(of: "_", with: " ").replacingOccurrences(of: "-", with: " ")
        return name.isEmpty ? raw : name
    }
}

/// A photo from disk, small and upright (the camera stores photos sideways with a tag saying so).
enum Thumbnail {
    private static let cache = NSCache<NSString, UIImage>()

    static func load(_ url: URL, maxSide: Int = 360) -> UIImage? {
        // A file that is written again (an avatar made anew) must not show its old picture.
        let changed = (try? url.resourceValues(forKeys: [.contentModificationDateKey]).contentModificationDate)?.timeIntervalSince1970 ?? 0
        let key = "\(url.path)|\(changed)" as NSString
        if let hit = cache.object(forKey: key) { return hit }
        guard let source = CGImageSourceCreateWithURL(url as CFURL, nil) else { return nil }
        let options: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maxSide,
        ]
        guard let image = CGImageSourceCreateThumbnailAtIndex(source, 0, options as CFDictionary) else { return nil }
        let result = UIImage(cgImage: image)
        cache.setObject(result, forKey: key)
        return result
    }
}

/// Shows a photo file as a thumbnail, loaded off the main thread.
struct PhotoThumbnail: View {
    let url: URL?
    @State private var image: UIImage?

    var body: some View {
        ZStack {
            Color.primary.opacity(0.08)
            if let image {
                Image(uiImage: image).resizable().scaledToFill()
            }
        }
        .task(id: url) {
            guard let url else { image = nil; return }
            image = await Task.detached(priority: .userInitiated) { Thumbnail.load(url) }.value
        }
    }
}
