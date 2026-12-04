// DAC Control: the MagSafe hi-fi DAC's settings, EQ, hearing test and self-measurement on an
// iPhone, over the DAC's USB MIDI port (firmware 3.3 and later; effects, calls and games 3.4).
import Foundation
import SwiftUI

@main
struct DacControlApp: App {
    @StateObject private var model = DacModel()

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(model)
                .tint(Palette.accentDynamic)
        }
    }
}

struct RootView: View {
    @EnvironmentObject private var model: DacModel
    @Environment(\.scenePhase) private var phase
    @Environment(\.colorScheme) private var scheme

    var body: some View {
        TabView {
            NavigationStack { OverviewView() }
                .tabItem { Label("Overview", systemImage: "speedometer") }
            NavigationStack { SoundView() }
                .tabItem { Label("Sound", systemImage: "speaker.wave.2") }
            NavigationStack { EqView() }
                .tabItem { Label("EQ", systemImage: "slider.vertical.3") }
            NavigationStack { HearingView() }
                .tabItem { Label("Hearing", systemImage: "ear") }
            NavigationStack { MoreView() }
                .tabItem { Label("More", systemImage: "ellipsis.circle") }
        }
        .overlay(alignment: .top) {
            if let b = model.banner {
                let pal = Palette(scheme)
                Text(b.text)
                    .font(.callout)
                    .padding(.horizontal, 14)
                    .padding(.vertical, 10)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .background(RoundedRectangle(cornerRadius: 10).fill(.regularMaterial))
                    .overlay {
                        RoundedRectangle(cornerRadius: 10)
                            .stroke(b.kind == .bad ? pal.bad : (b.kind == .warn ? pal.warn : Color.clear), lineWidth: 1.5)
                    }
                    .padding(.horizontal, 16)
                    .padding(.top, 4)
                    .onTapGesture { model.banner = nil }
                    .transition(.move(edge: .top).combined(with: .opacity))
            }
        }
        .animation(.easeOut(duration: 0.2), value: model.banner)
        .onAppear { model.start() }
        .onChange(of: phase) { p in
            if p == .active { model.resume() }
        }
    }
}

struct MoreView: View {
    @EnvironmentObject private var model: DacModel
    var body: some View {
        List {
            NavigationLink { EffectsView() } label: { Label("Effects", systemImage: "waveform.badge.plus") }
            NavigationLink { CallsView() } label: { Label("Calls", systemImage: "phone") }
            NavigationLink { GamesView() } label: { Label("Games", systemImage: "gamecontroller") }
            NavigationLink { MeasureView() } label: { Label("Measure", systemImage: "waveform.path.ecg") }
            NavigationLink { DisplayView() } label: { Label("Display", systemImage: "square.grid.3x3") }
            NavigationLink { MicView() } label: { Label("Mic", systemImage: "mic") }
            NavigationLink { DeviceView() } label: { Label("Device", systemImage: "gearshape") }
        }
        .navigationTitle("More")
        .dacToolbar()
    }
}
