// SPDX-License-Identifier: GPL-3.0-or-later
import SwiftUI

@main
struct HelloWorldApp: App {
    var body: some Scene {
        WindowGroup("Hello App") {
            ContentView()
        }
        .windowResizability(.contentSize)
    }
}

struct ContentView: View {
    @State private var showAlert = false

    var body: some View {
        Button("Say Hello") {
            showAlert = true
        }
        .frame(width: 300, height: 150)
        .alert("Hello, World!", isPresented: $showAlert) {
            Button("OK", role: .cancel) {}
        }
    }
}
