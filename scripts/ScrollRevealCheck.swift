import Foundation

@main
enum ScrollRevealCheck {
  static func main() {
    func check(_ y: CGFloat, _ height: CGFloat, _ current: CGFloat, _ expected: CGFloat) {
      let target = CGRect(x: 40, y: y, width: 160, height: height)
      let offset = revealOffset(target, top: current, height: 100)
      precondition(offset == expected)
      precondition(revealOffset(target, top: offset, height: 100) == offset)
    }
    let visible = CGRect(x: 0, y: 80, width: 34, height: 34)
    precondition(revealOffset(visible, top: 20, height: 100, centered: true) == 47)
    precondition(revealOffset(visible, top: 47, height: 100, centered: true) == 47)
    precondition(revealOffset(visible, top: 20, height: 100) == 20)
    check(40, 20, 20, 20)
    check(15, 20, 80, 15)
    check(140, 20, 10, 60)
    check(140.5, 20, 10, 60.5)
    check(40, 200, 80, 80)
    check(40, 200, 0, 40)
    check(40, 200, 220, 140)
  }
}
