import SwiftUI

enum Theme {
    static let accent = Color(red: 0.25, green: 0.62, blue: 0.95)
    static let canvas = Color(red: 0.11, green: 0.115, blue: 0.13)
    static let good = Color(red: 0.30, green: 0.78, blue: 0.47)
    static let warn = Color(red: 0.96, green: 0.66, blue: 0.22)
}

/// A titled block of the inspector.
struct Card<Content: View>: View {
    let title: String
    var symbol: String
    @ViewBuilder var content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Label(title, systemImage: symbol).font(.headline)
            content
        }
        .padding(14)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 12).fill(.background.secondary))
        .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(.separator.opacity(0.6)))
    }
}

/// A small coloured label on the canvas.
struct Chip: View {
    let text: String
    var symbol: String? = nil
    var tint: Color = .white

    var body: some View {
        HStack(spacing: 5) {
            if let symbol { Image(systemName: symbol) }
            Text(text)
        }
        .font(.caption.weight(.medium))
        .foregroundStyle(tint)
        .padding(.horizontal, 9).padding(.vertical, 5)
        .background(Capsule().fill(.black.opacity(0.45)))
    }
}

enum Format {
    static func clock(_ seconds: Double) -> String {
        let s = max(Int(seconds.rounded()), 0)
        return String(format: "%d:%02d", s / 60, s % 60)
    }
    static let day: DateFormatter = {
        let f = DateFormatter()
        f.locale = Locale(identifier: "tr_TR")
        f.dateStyle = .medium
        f.timeStyle = .short
        return f
    }()
}
