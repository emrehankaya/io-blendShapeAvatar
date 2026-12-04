import UIKit

/// What can be laid over the avatar to show how its face is being driven.
enum FaceOverlay: String, CaseIterable {
    case none
    /// A dot where each blendshape acts on the face; the ones at work are named, with their values.
    case points
    /// Every blendshape's value, as a table of bars.
    case values
}

/// Draws the overlay on top of the avatar's picture. The view that draws the avatar feeds it once per
/// frame with the weights the face has right now and where each blendshape's point is in the picture.
final class FaceOverlayView: UIView {
    private var kind = FaceOverlay.none
    private var values: [Float] = []
    private var anchors: [Float] = []           // per shape: x, y as fractions of the picture, 1 when facing the camera
    private var names: [String] = []
    private var shortNames: [String] = []
    private var skipped = 0

    /// Where the callouts may start, below what the screen puts on top of the avatar (top bar, camera preview).
    var topLeft: CGFloat = 232, topRight: CGFloat = 160

    private static let accent = UIColor(red: 0.36, green: 0.79, blue: 0.65, alpha: 1)      // Theme.good
    private static let nameFont = UIFont.systemFont(ofSize: 10, weight: .semibold)
    private static let numberFont = UIFont.monospacedDigitSystemFont(ofSize: 10, weight: .regular)

    override init(frame: CGRect) {
        super.init(frame: frame)
        backgroundColor = .clear
        isOpaque = false
        isUserInteractionEnabled = false
        contentMode = .redraw
        isAccessibilityElement = false
    }

    required init?(coder: NSCoder) { fatalError("not used") }

    /// "mouthLowerDownRight" -> "mouthLowerDown R": the side as one letter, to keep the labels narrow.
    /// Not for "mouthLeft" or "jawRight", where the word is the direction of the movement, not a side of the face.
    private static func short(_ name: String) -> String {
        for (side, letter) in [("Left", " L"), ("Right", " R")] where name.hasSuffix(side) {
            let stem = String(name.dropLast(side.count))
            return stem == "mouth" || stem == "jaw" ? name : stem + letter
        }
        return name
    }

    func update(kind: FaceOverlay, names: [String], values: [Float], anchors: [Float]) {
        if names != self.names {
            self.names = names
            shortNames = names.map(Self.short)
        }
        let changed = kind != self.kind
        self.kind = kind
        self.values = values
        self.anchors = anchors
        isHidden = kind == .none
        guard kind != .none else { return }
        // The dots must stay on the face, so they are drawn for every picture; the table need not be.
        skipped += 1
        if changed || kind == .points || skipped >= 3 {
            skipped = 0
            setNeedsDisplay()
        }
    }

    override func draw(_ rect: CGRect) {
        guard let context = UIGraphicsGetCurrentContext(), !values.isEmpty else { return }
        switch kind {
        case .none: break
        case .points: drawPoints(context)
        case .values: drawValues(context)
        }
    }

    // MARK: Points

    private struct Callout {
        let shape: Int
        let dot: CGPoint
        var y: CGFloat
    }

    private func drawPoints(_ context: CGContext) {
        let count = min(values.count, anchors.count / 3, names.count)
        var dots: [(shape: Int, at: CGPoint, value: CGFloat)] = []
        for k in 0..<count where anchors[3 * k + 2] > 0.5 {
            dots.append((k, CGPoint(x: CGFloat(anchors[3 * k]) * bounds.width, y: CGFloat(anchors[3 * k + 1]) * bounds.height), CGFloat(values[k])))
        }
        // Resting shapes: small pale dots. Shapes at work: larger, in the accent colour, growing with the value.
        for dot in dots where dot.value < 0.03 {
            let box = CGRect(x: dot.at.x - 2.25, y: dot.at.y - 2.25, width: 4.5, height: 4.5)
            context.setFillColor(UIColor(white: 1, alpha: 0.8).cgColor)
            context.fillEllipse(in: box)
            context.setStrokeColor(UIColor(white: 0, alpha: 0.35).cgColor)       // so that they show on pale skin too
            context.setLineWidth(0.75)
            context.strokeEllipse(in: box)
        }
        for dot in dots where dot.value >= 0.03 {
            let radius = 3 + 6 * min(dot.value, 1)
            let box = CGRect(x: dot.at.x - radius, y: dot.at.y - radius, width: 2 * radius, height: 2 * radius)
            context.setFillColor(Self.accent.withAlphaComponent(0.35 + 0.5 * min(dot.value, 1)).cgColor)
            context.fillEllipse(in: box)
            context.setStrokeColor(UIColor.white.withAlphaComponent(0.9).cgColor)
            context.setLineWidth(1)
            context.strokeEllipse(in: box)
        }

        // The shapes at work get a name and a number at the nearer edge of the picture, joined to their dot by a line.
        let active = dots.filter { $0.value >= 0.08 }.sorted { $0.value > $1.value }.prefix(16)
        let rowHeight: CGFloat = 19
        for leftSide in [true, false] {
            var column = active.filter { ($0.at.x < bounds.midX) == leftSide }
                .map { Callout(shape: $0.shape, dot: $0.at, y: $0.at.y) }
                .sorted { $0.y < $1.y }
            guard !column.isEmpty else { continue }
            // Keep the labels apart and inside the space they may use: push down from the top, then up from the bottom.
            let top = leftSide ? topLeft : topRight, bottom = bounds.height - 40
            for i in column.indices {
                column[i].y = max(column[i].y, i == 0 ? top : column[i - 1].y + rowHeight)
            }
            for i in column.indices.reversed() {
                column[i].y = min(column[i].y, i == column.count - 1 ? bottom : column[i + 1].y - rowHeight)
            }
            for callout in column {
                let name = NSAttributedString(string: shortNames[callout.shape], attributes: [.font: Self.nameFont, .foregroundColor: UIColor.white])
                let number = NSAttributedString(string: String(format: "%.2f", values[callout.shape]),
                                                attributes: [.font: Self.numberFont, .foregroundColor: Self.accent])
                let nameSize = name.size(), numberSize = number.size()
                let width = nameSize.width + 6 + numberSize.width + 12, height: CGFloat = 16
                let box = CGRect(x: leftSide ? 8 : bounds.width - 8 - width, y: callout.y - height / 2, width: width, height: height)
                let from = CGPoint(x: leftSide ? box.maxX : box.minX, y: box.midY)
                context.setStrokeColor(UIColor.white.withAlphaComponent(0.55).cgColor)
                context.setLineWidth(0.75)
                context.move(to: from)
                context.addLine(to: callout.dot)
                context.strokePath()
                context.setFillColor(UIColor(white: 0, alpha: 0.6).cgColor)
                context.addPath(UIBezierPath(roundedRect: box, cornerRadius: 8).cgPath)
                context.fillPath()
                name.draw(at: CGPoint(x: box.minX + 6, y: box.midY - nameSize.height / 2))
                number.draw(at: CGPoint(x: box.maxX - 6 - numberSize.width, y: box.midY - numberSize.height / 2))
            }
        }
    }

    // MARK: Values

    private func drawValues(_ context: CGContext) {
        let count = min(values.count, names.count)
        let columns = 2, rows = (count + columns - 1) / columns
        let top = max(topLeft, topRight), available = bounds.height - 34 - top       // below everything the screen puts on top
        let rowHeight = min(15, available / CGFloat(rows))
        let panel = CGRect(x: 8, y: top, width: bounds.width - 16, height: rowHeight * CGFloat(rows) + 12)
        context.setFillColor(UIColor(white: 0, alpha: 0.55).cgColor)
        context.addPath(UIBezierPath(roundedRect: panel, cornerRadius: 14).cgPath)
        context.fillPath()
        let columnWidth = (panel.width - 16) / CGFloat(columns)
        let nameFont = UIFont.systemFont(ofSize: min(10, rowHeight - 4), weight: .medium)
        let numberFont = UIFont.monospacedDigitSystemFont(ofSize: min(10, rowHeight - 4), weight: .regular)
        let numberWidth: CGFloat = 26, barWidth: CGFloat = 44
        for k in 0..<count {
            let value = CGFloat(min(max(values[k], 0), 1))
            let working = value >= 0.08
            let x = panel.minX + 8 + CGFloat(k / rows) * columnWidth, y = panel.minY + 6 + CGFloat(k % rows) * rowHeight
            let colour = working ? UIColor.white : UIColor(white: 1, alpha: 0.55)
            let name = NSAttributedString(string: shortNames[k], attributes: [.font: nameFont, .foregroundColor: colour])
            name.draw(with: CGRect(x: x, y: y, width: columnWidth - barWidth - numberWidth - 14, height: rowHeight),
                      options: [.usesLineFragmentOrigin, .truncatesLastVisibleLine], context: nil)
            let bar = CGRect(x: x + columnWidth - barWidth - numberWidth - 8, y: y + rowHeight / 2 - 2.5, width: barWidth, height: 5)
            context.setFillColor(UIColor(white: 1, alpha: 0.16).cgColor)
            context.addPath(UIBezierPath(roundedRect: bar, cornerRadius: 2.5).cgPath)
            context.fillPath()
            if value > 0.005 {
                context.setFillColor((working ? Self.accent : UIColor(white: 1, alpha: 0.5)).cgColor)
                context.addPath(UIBezierPath(roundedRect: CGRect(x: bar.minX, y: bar.minY, width: max(bar.width * value, 3), height: bar.height), cornerRadius: 2.5).cgPath)
                context.fillPath()
            }
            let number = NSAttributedString(string: String(format: "%.2f", values[k]), attributes: [.font: numberFont, .foregroundColor: working ? Self.accent : colour])
            number.draw(at: CGPoint(x: x + columnWidth - numberWidth - 4, y: y + (rowHeight - number.size().height) / 2 - 1))
        }
    }
}
