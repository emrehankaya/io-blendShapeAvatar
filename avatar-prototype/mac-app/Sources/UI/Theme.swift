import SwiftUI

enum Theme {
    static let accent = Color(red: 0.25, green: 0.62, blue: 0.95)
    static let canvas = Color(red: 0.11, green: 0.115, blue: 0.13)
    static let good = Color(red: 0.30, green: 0.78, blue: 0.47)
    static let warn = Color(red: 0.96, green: 0.66, blue: 0.22)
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
