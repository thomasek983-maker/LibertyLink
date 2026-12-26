// SPDX-License-Identifier: GPL-3.0-only
import Foundation

@main struct MacGameLanguageFixture {
    static func main() throws {
        precondition(CommandLine.arguments.count == 2)
        let child = URL(fileURLWithPath: CommandLine.arguments[1])
        let defaults = UserDefaults(suiteName:"llmp-language-fixture-"+UUID().uuidString)!
        // Volatile fixture domain only: never write persistent ordinary preferences.
        func set(_ value: String?) {
            defaults.setVolatileDomain(value.map { [MacLanguagePreference.key:$0] } ?? [:], forName: UserDefaults.argumentDomain)
        }
        defer { defaults.removeVolatileDomain(forName:UserDefaults.argumentDomain) }
        func spawn(_ code:String) throws {
            let p=Process()
            p.executableURL=child
            p.arguments=[code]
            let base=["PATH":"/usr/bin:/bin",MacLanguagePreference.key:"invalid-inherited"]
            p.environment=MacLanguagePreference.gameEnvironment(base,language:code)
            precondition(p.environment?[MacLanguagePreference.key]==code)
            precondition(p.environment?["PATH"]==base["PATH"])
            try p.run();p.waitUntilExit()
            precondition(p.terminationReason == .exit && p.terminationStatus==0)
        }
        set("cs")
        let first = MacLanguagePreference.current(defaults:defaults,systemLanguage:"en")
        precondition(first == "cs")
        set("en")
        let second = MacLanguagePreference.current(defaults:defaults,systemLanguage:"cs")
        precondition(second == "en")
        // A second picker change cannot change the captured first launch intent.
        try spawn(first);try spawn(second)
        set("cs-CZ")
        let invalid = MacLanguagePreference.current(defaults:defaults,systemLanguage:"cs")
        precondition(invalid == "cs");try spawn(invalid)
        set(nil)
        let missing = MacLanguagePreference.current(defaults:defaults,systemLanguage:"de")
        precondition(missing == "en");try spawn(missing)
        precondition(MacLanguagePreference.code(stored:nil,systemLanguage:"cs")=="cs")
        precondition(MacLanguagePreference.gameEnvironment([:],language:"unsupported")[MacLanguagePreference.key]=="en")
        print("Mac launcher captured cs/en preference, invalid/missing fallback and exact native child environment PASS")
    }
}
