#include "unit/Export/XmlTree.hpp"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <variant>

namespace {

// Why the text isn't well-formed, or the empty text when it is.
std::string Problem(std::string_view text) {
    const std::variant<XmlTree::Element, std::string> read = XmlTree::Read(text);
    return std::holds_alternative<std::string>(read) ? std::get<std::string>(read) : std::string{};
}

} // namespace

TEST(XmlTree, ReadsElementsAttributesAndDecodedText) {
    const auto read =
        XmlTree::Read("<!DOCTYPE html>\n<html lang=\"en\"><head><meta charset=\"utf-8\"/>"
                      "<title>a &lt;b&gt; &amp; &quot;c&quot; &apos;d&#39; &#xfc;</title>"
                      "</head><body x=\"1 &amp; 2\"></body></html>\n");
    ASSERT_TRUE(std::holds_alternative<XmlTree::Element>(read)) << std::get<std::string>(read);
    const XmlTree::Element& root = std::get<XmlTree::Element>(read);
    EXPECT_EQ(root.mName, "html");
    EXPECT_EQ(root.Attribute("lang"), "en");
    ASSERT_EQ(root.All("title").size(), 1U);
    EXPECT_EQ(root.All("title").front()->mText, "a <b> & \"c\" 'd' \xC3\xBC");
    EXPECT_EQ(root.All("meta").size(), 1U);
    EXPECT_EQ(root.All("body").front()->Attribute("x"), "1 & 2");
    EXPECT_FALSE(root.All("body").front()->Attribute("y").has_value());
}

TEST(XmlTree, AcceptsADeclarationAndAGreaterThanSignInText) {
    EXPECT_EQ(Problem("<?xml version=\"1.0\"?>\n<a>1 > 0</a>"), "");
}

TEST(XmlTree, RejectsWhatIsNotWellFormed) {
    EXPECT_NE(Problem("<a><b></a></b>"), "");
    EXPECT_NE(Problem("<a>&</a>"), "");
    EXPECT_NE(Problem("<a>&nbsp;</a>"), "");
    EXPECT_NE(Problem("<a>&#;</a>"), "");
    EXPECT_NE(Problem("<a x=\"<\"/>"), "");
    EXPECT_NE(Problem("<a x=\"1\" x=\"2\"/>"), "");
    EXPECT_NE(Problem("<a x='1'/>"), "");
    EXPECT_NE(Problem("<a x=\"1\"y=\"2\"/>"), "");
    EXPECT_NE(Problem("<a/><b/>"), "");
    EXPECT_NE(Problem("<a><!-- no --></a>"), "");
    EXPECT_NE(Problem("<!DOCTYPE svg><a/>"), "");
    EXPECT_NE(Problem("<a>"), "");
    EXPECT_NE(Problem("text"), "");
    EXPECT_NE(Problem(""), "");
}
