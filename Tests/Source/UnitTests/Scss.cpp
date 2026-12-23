#include "../../../Source/Core/Scss/ScssCompiler.h"
#include "../Common/TestsInterface.h"
#include "../Common/TestsShell.h"
#include <RmlUi/Core/StringUtilities.h>
#include <doctest.h>

using namespace Rml;

static String Normalize(const String& text)
{
	String result;
	for (const char character : text)
	{
		if (!StringUtilities::IsWhitespace(character))
			result += character;
		else if (!result.empty() && result.back() != ' ')
			result += ' ';
	}
	return StringUtilities::StripWhitespace(result);
}

static String Compile(const String& source, const UnorderedMap<String, String>& files = {})
{
	Scss::Compiler compiler([&files](const String& path, String& contents) {
		const auto it = files.find(path);
		if (it == files.end())
			return false;
		contents = it->second;
		return true;
	});
	return Normalize(compiler.Compile(source, "ui/main.scss"));
}

static void CheckValue(const String& expression, const String& expected)
{
	CAPTURE(expression);
	CHECK(Compile("$a: 10px; $b: 4; $c: #336699; $list: 1px 2px 3px; $map: (small: 8px, large: 16px); a { v: " + expression + "; }") ==
		"a { v: " + expected + "; }");
}

TEST_CASE("Scss.plain_style_sheets_are_kept")
{
	const Vector<String> declarations = {
		"font-family: \"Lato Latin\", serif",
		"content: \"\\201C\"",
		"content: \"a\\\"; }\"",
		"margin: 0 -5px auto 10%",
		"grid-area: 1 / 2 / span 3 / -1",
		"grid-template-areas: \"a a\" \"b c\"",
		"background: url(images/a-b.png) 0 0 / cover, rgba(0, 0, 0, .5)",
		"width: calc(100% - 20px * 2)",
		"transition: opacity 0.3s cubic-bezier(.2, .8, 0, 1), transform 1s",
		"decorator: image(icons/arrow.png scale-down center) border-box",
		"filter: saturate(1.5) invert(1)",
		"color: var(--accent, #fff)",
	};
	for (const String& declaration : declarations)
		CHECK(Compile("a:hover > b, .c { " + declaration + "; }") == "a:hover > b, .c { " + declaration + "; }");

	CHECK(Compile("@keyframes fade { from { opacity: 0; } 50% { opacity: 0.2; } to { opacity: 1; } }") ==
		"@keyframes fade { from { opacity: 0; } 50% { opacity: 0.2; } to { opacity: 1; } }");
	CHECK(Compile("@spritesheet theme { src: a.png; icon: 0px 0px 10px 10px; } a { b: c; }") ==
		"@spritesheet theme { src: a.png; icon: 0px 0px 10px 10px; } a { b: c; }");
	CHECK(Compile("@media (max-width: 600px) { a { b: c; } } d { e: f; }") == "@media (max-width: 600px) { a { b: c; } } d { e: f; }");
}

TEST_CASE("Scss.lines_are_kept")
{
	Scss::Compiler compiler([](const String&, String&) { return false; });
	const String result = compiler.Compile("// comment\n$a: 1px;\na {\n\tb {\n\t\tc: $a;\n\t}\n}\n", "main.scss");
	CHECK(std::count(result.begin(), result.begin() + result.find("c: 1px"), '\n') == 4);
}

TEST_CASE("Scss.nesting")
{
	CHECK(Compile(".a { b: 1; .c { d: 2; } &:hover, &-x { e: 3; } > f { g: 4; } }") ==
		".a { b: 1; } .a .c { d: 2; } .a:hover, .a-x { e: 3; } .a > f { g: 4; }");
	CHECK(Compile(".a, .b { .theme & { c: 1; } }") == ".theme .a, .theme .b { c: 1; }");
	CHECK(Compile(".a { font: { size: 10px; family: Lato; } }") == ".a { font-size: 10px; font-family: Lato; }");
	CHECK(Compile(".a { @media (min-width: 10px) { b: 1; @media (max-width: 20px) { c: 2; } } }") ==
		"@media (min-width: 10px) { .a { b: 1; } } @media (min-width: 10px) and (max-width: 20px) { .a { c: 2; } }");
	CHECK(Compile(".a { @at-root .b { c: 1; } @at-root #{&}-d { e: 2; } }") == ".b { c: 1; } .a-d { e: 2; }");
	CHECK(Compile("$bp: 600px; @media (max-width: $bp - 1px) { a { b: c; } }") == "@media (max-width: 599px) { a { b: c; } }");
}

TEST_CASE("Scss.expressions")
{
	// Colors can only be parsed while the library is initialized.
	TestsShell::GetContext();

	CheckValue("$a * 2", "20px");
	CheckValue("$a*2 + 5px", "25px");
	CheckValue("$a / 4", "2.5px");
	CheckValue("math.div($a, $b)", "2.5px");
	CheckValue("-$a", "-10px");
	CheckValue("0 (-$a) auto", "0 -10px auto");
	CheckValue("(1 + 2) * 3", "9");
	CheckValue("10 % 4", "2");
	CheckValue("1 / 2", "1 / 2");
	CheckValue("(1 / 2)", "0.5");
	CheckValue("calc(100% - $a)", "calc(100% - 10px)");
	CheckValue("calc(100% - #{$a * 2})", "calc(100% - 20px)");
	CheckValue("translate($a, $a + 1px)", "translate(10px, 11px)");
	CheckValue("if($b > 3 and not false, yes, no)", "yes");
	CheckValue("if($a == 10px, 1, 2)", "1");
	CheckValue("\"a\" + $b", "\"a4\"");
	CheckValue("\"size-#{$b}\"", "\"size-4\"");
	CheckValue("nth($list, 2) nth($list, -1) length($list)", "2px 3px 3");
	CheckValue("map-get($map, large)", "16px");
	CheckValue("map-get($map, none) + 1px", "1px");
	CheckValue("darken($c, 10%)", "#264d73ff");
	CheckValue("rgba($c, 0.5)", "#33669980");
	CheckValue("rgba(white, 0.5) rgba(#fff, 0.5)", "#ffffff80 #ffffff80");
	CheckValue("rgba(var(--rgb), 0.5) saturate(1.5)", "rgba(var(--rgb), 0.5) saturate(1.5)");
	CheckValue("mix(#ff0000, #0000ff, 25%)", "#4000bfff");
	CheckValue("percentage(0.25) round(1.5px) max($a, 12px)", "25% 2px 12px");
	CheckValue("scale-color($c, $lightness: 50%)", "#8cb3d9ff");
	CheckValue("to-upper-case(abc) str-length(\"abc\") type-of($c)", "ABC 3 color");

	TestsShell::ShutdownShell();
}

TEST_CASE("Scss.variables")
{
	CHECK(Compile("$a: 1; $a: 2 !default; $b: 3 !default; x { y: $a $b; }") == "x { y: 1 3; }");
	CHECK(Compile("$a: 1; x { $a: 2; y: $a; } z { y: $a; }") == "x { y: 2; } z { y: 1; }");
	CHECK(Compile("$a: 1; x { $a: 2 !global; y: $a; } z { y: $a; }") == "x { y: 2; } z { y: 2; }");
	CHECK(Compile("$name: size; $side: left; .#{$name}-1 { margin-#{$side}: 1px; }") == ".size-1 { margin-left: 1px; }");
	CHECK(Compile("x { a: null; b: 1; c: if(false, 1, null); }") == "x { a: null; b: 1; }");
}

TEST_CASE("Scss.control_flow")
{
	const String themes = "$dark: %s; a { @if $dark == 1 { b: 1; } @else if $dark == 2 { b: 2; } @else { b: 3; } }";
	CHECK(Compile(CreateString(themes.c_str(), "1")) == "a { b: 1; }");
	CHECK(Compile(CreateString(themes.c_str(), "2")) == "a { b: 2; }");
	CHECK(Compile(CreateString(themes.c_str(), "3")) == "a { b: 3; }");

	CHECK(Compile("@for $i from 1 through 3 { .w-#{$i} { width: 10px * $i; } }") ==
		".w-1 { width: 10px; } .w-2 { width: 20px; } .w-3 { width: 30px; }");
	CHECK(Compile("@for $i from 1 to 3 { .w-#{$i} { width: $i; } }") == ".w-1 { width: 1; } .w-2 { width: 2; }");
	CHECK(Compile("@each $name in red, blue { .#{$name} { color: $name; } }") == ".red { color: red; } .blue { color: blue; }");
	CHECK(Compile("@each $name, $size in (s: 8px, l: 16px) { .#{$name} { font-size: $size; } }") == ".s { font-size: 8px; } .l { font-size: 16px; }");
	CHECK(Compile("$i: 3; a { @while $i > 0 { w: $i; $i: $i - 1 !global; } }") == "a { w: 3; w: 2; w: 1; }");
	CHECK(Compile("@keyframes k { @for $i from 0 through 2 { #{$i * 50%} { left: $i * 1px; } } }") ==
		"@keyframes k { 0% { left: 0px; } 50% { left: 1px; } 100% { left: 2px; } }");
}

TEST_CASE("Scss.mixins_and_functions")
{
	CHECK(Compile("@mixin card($pad, $color: red) { padding: $pad; color: $color; } a { @include card(4px); } b { @include card($color: blue, $pad: "
	              "1px); }") == "a { padding: 4px; color: red; } b { padding: 1px; color: blue; }");
	CHECK(Compile("@mixin on-hover { &:hover { @content; } } a { $c: red; @include on-hover { color: $c; } }") == "a:hover { color: red; }");
	CHECK(Compile("@mixin sizes { @each $s in 1, 2 { @content($s); } } a { @include sizes using ($n) { .s#{$n} { w: $n; } } }") ==
		"a .s1 { w: 1; } a .s2 { w: 2; }");
	CHECK(Compile("@mixin all($props...) { transition: $props; } a { @include all(opacity 1s, color 2s); }") ==
		"a { transition: opacity 1s, color 2s; }");
	CHECK(Compile("@function double($x) { @return $x * 2; } a { w: double(4px); }") == "a { w: 8px; }");
	CHECK(Compile("@function sum($n) { @if $n <= 1 { @return 1; } @return $n + sum($n - 1); } a { w: sum(4); }") == "a { w: 10; }");
}

TEST_CASE("Scss.extend")
{
	CHECK(Compile("%card { a: 1; &:hover { b: 2; } } .x { @extend %card; c: 3; } .y { @extend %card; }") ==
		".x, .y { a: 1; } .x:hover, .y:hover { b: 2; } .x { c: 3; }");
	CHECK(Compile(".a { b: 1; } .a-c { b: 2; } .d { @extend .a; }") == ".a, .d { b: 1; } .a-c { b: 2; }");
}

TEST_CASE("Scss.modules")
{
	const UnorderedMap<String, String> files = {
		{"ui/_theme.scss", "$gap: 4px !default; $dark: black; @mixin box { padding: $gap; } @function twice($x) { @return $x * 2; }"},
		{"ui/parts/button.scss", "@import \"../theme\"; .button { padding: $gap; }"},
		{"ui/theme.scss", "$gap: 9px; .t { a: b; }"},
		{"ui/all.scss", "@forward \"_theme\";"},
	};
	CHECK(Compile("@use \"_theme\"; a { @include theme.box; b: theme.twice(theme.$gap); }", files) == "a { padding: 4px; b: 8px; }");
	CHECK(Compile("@use \"_theme\" as t with ($gap: 7px); a { @include t.box; }", files) == "a { padding: 7px; }");
	CHECK(Compile("@use \"_theme\" as *; a { @include box; c: $dark; }", files) == "a { padding: 4px; c: black; }");
	CHECK(Compile("@use \"all\"; a { c: all.$dark; }", files) == "a { c: black; }");
	CHECK(Compile("@import \"theme\"; a { b: $gap; }", files) == ".t { a: b; } a { b: 9px; }");
	CHECK(Compile("@use \"sass:math\"; @use \"sass:color\" as c; a { w: math.div(10px, 4); d: math.$pi; e: c.adjust(#000, $lightness: 50%); }") ==
		"a { w: 2.5px; d: 3.141593; e: #808080ff; }");
}

TEST_CASE("Scss.warnings")
{
	TestsShell::GetContext();
	TestsSystemInterface* system_interface = TestsShell::GetTestsSystemInterface();

	system_interface->SetNumExpectedWarnings(1);
	CHECK(Compile("a { b: $missing; c: 1; }") == "a { c: 1; }");
	system_interface->SetNumExpectedWarnings(1);
	Compile("a { @include missing; }");
	system_interface->SetNumExpectedWarnings(1);
	Compile("@import \"missing\";");
	system_interface->SetNumExpectedWarnings(0);

	TestsShell::ShutdownShell();
}
