import SwiftUI

/// Runs the fitting core on a recorded capture bundled with the app and shows how long
/// each step takes on this device. The work is identical to tools/compare_core.py on the Mac.
final class SpeedTestModel: ObservableObject {
    struct Row: Identifiable {
        let id = UUID()
        let title: String
        let value: String
    }

    @Published var rows: [Row] = []
    @Published var running = false
    @Published var message = ""

    func run() {
        guard !running else { return }
        guard let template = Bundle.main.path(forResource: "template_ict", ofType: "pack"),
              let fixture = Bundle.main.path(forResource: "bench_fixture", ofType: "pack") else {
            message = "Şablon ya da örnek çekim uygulama paketinde yok."
            return
        }
        running = true
        rows = []
        message = "Çalışıyor…"
        DispatchQueue.global(qos: .userInitiated).async {
            var found: [Row] = []
            var failure = ""
            for (name, useDepth) in [("Yalnızca fotoğraf", Int32(0)), ("Derinlikle (TrueDepth)", Int32(1))] {
                var timing = avc_fixture_timing()
                var error = [CChar](repeating: 0, count: 256)
                let status = avc_run_fixture(template, fixture, useDepth, 5, nil, &timing, &error, error.count)
                if status != 0 {
                    failure = String(cString: error)
                    break
                }
                if found.isEmpty {
                    found.append(Row(title: "Şablonu yükleme", value: Self.ms(timing.seconds_load_template)))
                }
                found.append(Row(title: "\(name): oturtma", value: Self.ms(timing.seconds_fit)))
                if useDepth == 1 {
                    found.append(Row(title: "\(name): serbest yüzey", value: Self.ms(timing.seconds_refine)))
                }
                found.append(Row(title: "\(name): katsayı büyüklüğü", value: String(format: "%.3f", timing.coefficient_rms)))
            }
            DispatchQueue.main.async {
                self.rows = found
                self.running = false
                self.message = failure.isEmpty
                    ? "\(Self.deviceModel()), 3 çekim, 5 denemenin en iyisi"
                    : "Hata: \(failure)"
            }
        }
    }

    private static func ms(_ seconds: Double) -> String {
        String(format: "%.0f ms", seconds * 1000)
    }

    private static func deviceModel() -> String {
        var info = utsname()
        uname(&info)
        return withUnsafePointer(to: &info.machine) {
            $0.withMemoryRebound(to: CChar.self, capacity: 1) { String(cString: $0) }
        }
    }
}

struct SpeedTestView: View {
    @StateObject private var model = SpeedTestModel()

    var body: some View {
        NavigationStack {
            List {
                Section {
                    ForEach(model.rows) { row in
                        HStack {
                            Text(row.title)
                            Spacer()
                            Text(row.value).monospacedDigit().foregroundStyle(.secondary)
                        }
                    }
                } footer: {
                    Text(model.message)
                }
                Section {
                    Button(model.running ? "Çalışıyor…" : "Yeniden çalıştır") { model.run() }
                        .disabled(model.running)
                } footer: {
                    Text("Kayıtlı bir çekim üzerinde yüz oturtma çekirdeği çalıştırılır. Yüz noktalarını ve normalleri bulan modeller bu sürelere dahil değildir.")
                }
            }
            .navigationTitle("Hız testi")
            .navigationBarTitleDisplayMode(.inline)
        }
        .onAppear { model.run() }
    }
}
