import Foundation

@main enum ProtocolTests {
    static func main() {
        let navigation = Data([1, 8, 7, 6, 5, 4, 3, 2, 1, 11, 0, 0, 0] + Array("about:blank".utf8))
        let parsed = BrowserCommand(navigation)!
        assert(parsed.sequence == 0x0102030405060708 && parsed.url == "about:blank")
        assert(BrowserCommand(Data(navigation.dropLast())) == nil)
        var invalidUTF8 = navigation
        invalidUTF8[13] = 255
        assert(BrowserCommand(invalidUTF8) == nil)
        var embeddedNUL = navigation
        embeddedNUL[13] = 0
        assert(BrowserCommand(embeddedNUL) == nil)
        var unexpectedURL = navigation
        unexpectedURL[0] = 2
        assert(BrowserCommand(unexpectedURL) == nil)
        assert(BrowserCommand(Data([4, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]))?.opcode == 4)
        assert(BrowserCommand(Data([6, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0])) == nil)
        func command(_ opcode: UInt8, _ sequence: UInt8) -> BrowserCommand {
            BrowserCommand(Data([opcode, sequence, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]))!
        }
        var queue = BrowserCommands()
        assert(queue.accept(command(4, 1)))
        assert(queue.accept(command(3, 2)))
        assert(!queue.accept(command(4, 1)))
        assert(!queue.accept(command(3, 2)))
        assert(queue.take()?.opcode == 3)
        assert(queue.take() == nil)
        assert(queue.accept(command(4, 3)))
        assert(queue.accept(command(0, 4)))
        assert(!queue.accept(command(4, 3)))
        assert(queue.take() == nil)
        print("Browser binary command tests passed")
    }
}
