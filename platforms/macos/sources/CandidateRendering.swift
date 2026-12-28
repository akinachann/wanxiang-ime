/* SPDX-License-Identifier: GPL-3.0-or-later */
// Text layout shared by the IMK panel and the settings preview.
// Derived from SquirrelPanel.swift, Leo Liu, 2024.
import AppKit

extension SquirrelView {
  static func candidateIndex(_ index: Int, count: Int, reversed: Bool) -> Int {
    reversed && (0..<count).contains(index) ? count - 1 - index : index
  }

  func render(preedit: String, selection selRange: NSRange, candidates: [String], comments: [String], labels: [String],
              highlighted index: Int, reversed: Bool, page: Int, lastPage: Bool, size: NSSize,
              inputController: SquirrelInputController? = nil) {
    let theme = currentTheme
    let linear = theme.linear
    let vertical = theme.vertical
    let text = NSMutableAttributedString()
    let preeditRange: NSRange
    let highlightedPreeditRange: NSRange

    if !preedit.isEmpty {
      preeditRange = NSRange(location: 0, length: preedit.utf16.count)
      highlightedPreeditRange = selRange

      let line = NSMutableAttributedString(string: preedit)
      line.addAttributes(theme.preeditAttrs, range: preeditRange)
      line.addAttributes(theme.preeditHighlightedAttrs, range: selRange)
      text.append(line)

      text.addAttribute(.paragraphStyle, value: theme.preeditParagraphStyle, range: NSRange(location: 0, length: text.length))
      if !candidates.isEmpty {
        text.append(NSAttributedString(string: "\n", attributes: theme.preeditAttrs))
      }
    } else {
      preeditRange = .empty
      highlightedPreeditRange = .empty
    }

    var candidateRanges = [NSRange]()
    for row in candidates.indices {
      let i = Self.candidateIndex(row, count: candidates.count, reversed: reversed)
      let attrs = i == index ? theme.highlightedAttrs : theme.attrs
      let labelAttrs = i == index ? theme.labelHighlightedAttrs : theme.labelAttrs
      var commentAttrs = i == index ? theme.commentHighlightedAttrs : theme.commentAttrs

      let label = if theme.candidateFormat.contains(/\[label\]/) {
        if labels.count > 1 && i < labels.count {
          labels[i]
        } else if labels.count == 1 && i < labels.first!.count {
          String(labels.first![labels.first!.index(labels.first!.startIndex, offsetBy: i)])
        } else {
          "\(i+1)"
        }
      } else {
        ""
      }

      let candidate = theme.displayCandidate(candidates[i].precomposedStringWithCanonicalMapping)
      let comment = comments.indices.contains(i) ? comments[i].precomposedStringWithCanonicalMapping : ""

      let line = NSMutableAttributedString(string: theme.candidateFormat, attributes: labelAttrs)
      let candidateText = NSMutableAttributedString(string: candidate, attributes: attrs)
      if candidate.count <= 5 {
        preventLineBreaks(in: candidateText)
      }
      // Apply semantic accent/warning colors only for non-highlighted rows
      if let inputController, !inputController.specialCommentIndices.isEmpty && i != index {
        if let accent = inputController.specialCommentIndices[.commentHighlight], accent.contains(i) {
          commentAttrs[.foregroundColor] = theme.accentCommentTextColor
        } else if let warning = inputController.specialCommentIndices[.commentWarning], warning.contains(i) {
          commentAttrs[.foregroundColor] = theme.warningCommentTextColor
        }
      }
      let labelText = NSAttributedString(string: label, attributes: labelAttrs)
      let commentText = NSAttributedString(string: comment, attributes: commentAttrs)
      replace(placeholder: "[label]", in: line, with: labelText)
      let labeledLine = line.copy() as! NSAttributedString
      replace(placeholder: "[candidate]", in: line, with: candidateText)
      replace(placeholder: "[comment]", in: line, with: commentText)

      if line.length <= 10 {
        preventLineBreaks(in: line)
      }

      let lineSeparator = NSAttributedString(string: linear ? "  " : "\n", attributes: attrs)
      if row > 0 {
        text.append(lineSeparator)
      }
      let str = lineSeparator.mutableCopy() as! NSMutableAttributedString
      if vertical {
        str.addAttribute(.verticalGlyphForm, value: 1, range: NSRange(location: 0, length: str.length))
      }
      separatorWidth = str.boundingRect(with: .zero).width

      let paragraphStyleCandidate = (row == 0 ? theme.firstParagraphStyle : theme.paragraphStyle).mutableCopy() as! NSMutableParagraphStyle
      if linear {
        paragraphStyleCandidate.paragraphSpacingBefore -= theme.linespace
        paragraphStyleCandidate.lineSpacing = theme.linespace
      }
      if !linear, let labelEnd = labeledLine.string.firstMatch(of: /\[(candidate|comment)\]/)?.range.lowerBound {
        let labelString = labeledLine.attributedSubstring(from: NSRange(location: 0, length: labelEnd.utf16Offset(in: labeledLine.string)))
        let labelWidth = labelString.boundingRect(with: .zero, options: [.usesLineFragmentOrigin]).width
        paragraphStyleCandidate.headIndent = labelWidth
      }
      line.addAttribute(.paragraphStyle, value: paragraphStyleCandidate, range: NSRange(location: 0, length: line.length))

      candidateRanges.append(NSRange(location: text.length, length: line.length))
      text.append(line)
    }

    textView.textContentStorage?.attributedString = text
    textView.setLayoutOrientation(vertical ? .vertical : .horizontal)

    textContainer.widthTracksTextView = false
    textContainer.heightTracksTextView = false
    textContainer.size = size
    textLayoutManager.ensureLayout(for: textLayoutManager.documentRange)
    textView.scrollToBeginningOfDocument(nil)
    drawView(candidateRanges: candidateRanges,
             hilightedIndex: Self.candidateIndex(index, count: candidates.count, reversed: reversed),
             preeditRange: preeditRange, highlightedPreeditRange: highlightedPreeditRange,
             canPageUp: page > 0, canPageDown: !lastPage)
  }
}

private extension SquirrelView {
  func replace(placeholder: String, in text: NSMutableAttributedString, with replacement: NSAttributedString) {
    let string = text.string
    for range in string.ranges(of: placeholder).reversed() {
      text.replaceCharacters(in: convert(range: range, in: string), with: replacement)
    }
  }

  func preventLineBreaks(in text: NSMutableAttributedString) {
    let string = text.string
    let range = convert(range: string.dropFirst().startIndex..<string.endIndex, in: string)
    text.addAttribute(.noBreak, value: true, range: range)
  }

  func convert(range: Range<String.Index>, in string: String) -> NSRange {
    let startPos = range.lowerBound.utf16Offset(in: string)
    let endPos = range.upperBound.utf16Offset(in: string)
    return NSRange(location: startPos, length: endPos - startPos)
  }
}
