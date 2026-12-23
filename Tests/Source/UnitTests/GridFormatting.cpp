#include "../Common/TestsShell.h"
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <doctest.h>

using namespace Rml;

static const String document_grid_rml = R"(
<rml>
<head>
	<style>
		body { display: block; left: 0; top: 0; width: 600px; height: 400px; }
		div { display: block; }
		#grid { display: grid; width: 600px; %s }
		%s
	</style>
</head>
<body>
	<div id="grid">%s</div>
</body>
</rml>
)";

struct ExpectedBox {
	float left, top, width, height;
};

static void CheckGrid(const String& grid_style, const String& item_style, const String& items, const Vector<ExpectedBox>& expected_boxes)
{
	Context* context = TestsShell::GetContext();
	REQUIRE(context);

	const String rml = CreateString(document_grid_rml.c_str(), grid_style.c_str(), item_style.c_str(), items.c_str());
	CAPTURE(grid_style);
	CAPTURE(item_style);
	ElementDocument* document = context->LoadDocumentFromMemory(rml);
	REQUIRE(document);
	document->Show();
	TestsShell::RenderLoop();

	Element* grid = document->GetElementById("grid");
	REQUIRE(grid->GetNumChildren() == (int)expected_boxes.size());
	for (int i = 0; i < grid->GetNumChildren(); i++)
	{
		CAPTURE(i);
		Element* item = grid->GetChild(i);
		const Vector2f offset = item->GetAbsoluteOffset(BoxArea::Border) - grid->GetAbsoluteOffset(BoxArea::Content);
		const Vector2f size = item->GetBox().GetSize(BoxArea::Border);
		CHECK(offset.x == doctest::Approx(expected_boxes[i].left));
		CHECK(offset.y == doctest::Approx(expected_boxes[i].top));
		CHECK(size.x == doctest::Approx(expected_boxes[i].width));
		CHECK(size.y == doctest::Approx(expected_boxes[i].height));
	}

	document->Close();
	TestsShell::ShutdownShell();
}

TEST_CASE("GridFormatting.track_sizes")
{
	const String items = "<div/><div/><div/>";
	const String height = "#grid > div { height: 20px; }";

	CheckGrid("grid-template-columns: 100px 1fr 2fr;", height, items,
		{{0, 0, 100, 20}, {100, 0, 500 / 3.f, 20}, {100 + 500 / 3.f, 0, 1000 / 3.f, 20}});
	CheckGrid("grid-template-columns: repeat(3, 1fr); gap: 30px;", height, items, {{0, 0, 180, 20}, {210, 0, 180, 20}, {420, 0, 180, 20}});
	CheckGrid("grid-template-columns: 25% 50% 25%;", height, items, {{0, 0, 150, 20}, {150, 0, 300, 20}, {450, 0, 150, 20}});
	CheckGrid("grid-template-columns: minmax(50px, 100px) minmax(400px, 1fr) auto;", height, items,
		{{0, 0, 100, 20}, {100, 0, 500, 20}, {600, 0, 0, 20}});
	CheckGrid("grid-template-columns: calc(100% - 500px) 200px 300px;", height, items, {{0, 0, 100, 20}, {100, 0, 200, 20}, {300, 0, 300, 20}});
	CheckGrid("grid-template-columns: 200px 200px;", height, items, {{0, 0, 200, 20}, {200, 0, 200, 20}, {0, 20, 200, 20}});
	CheckGrid("", height, items, {{0, 0, 600, 20}, {0, 20, 600, 20}, {0, 40, 600, 20}});
}

TEST_CASE("GridFormatting.auto_repeat")
{
	const String height = "#grid > div { height: 20px; }";
	const String items = "<div/><div/><div/>";

	CheckGrid("grid-template-columns: repeat(auto-fill, 250px);", height, items, {{0, 0, 250, 20}, {250, 0, 250, 20}, {0, 20, 250, 20}});
	CheckGrid("grid-template-columns: repeat(auto-fill, minmax(100px, 1fr));", height, items,
		{{0, 0, 100, 20}, {100, 0, 100, 20}, {200, 0, 100, 20}});
	CheckGrid("grid-template-columns: repeat(auto-fit, minmax(100px, 1fr));", height, items, {{0, 0, 200, 20}, {200, 0, 200, 20}, {400, 0, 200, 20}});
	CheckGrid("grid-template-columns: repeat(auto-fill, 140px); gap: 13px;", height, items, {{0, 0, 140, 20}, {153, 0, 140, 20}, {306, 0, 140, 20}});
}

TEST_CASE("GridFormatting.placement")
{
	const String three_columns = "grid-template-columns: repeat(3, 200px); grid-auto-rows: 50px;";
	const String items = "<div id='a'/><div id='b'/><div id='c'/>";

	CheckGrid(three_columns, "#a { grid-column: 2 / 4; } #b { grid-row: 1; }", items, {{200, 0, 400, 50}, {0, 0, 200, 50}, {0, 50, 200, 50}});
	CheckGrid(three_columns, "#a { grid-column: span 2; } #b { grid-column: span 2; }", items,
		{{0, 0, 400, 50}, {0, 50, 400, 50}, {400, 50, 200, 50}});
	CheckGrid(three_columns + "grid-auto-flow: dense;", "#a { grid-column: span 2; } #b { grid-column: span 2; }", items,
		{{0, 0, 400, 50}, {0, 50, 400, 50}, {400, 0, 200, 50}});
	CheckGrid(three_columns, "#a { grid-column: 1 / -1; } #b { grid-column: -2; } #c { grid-area: 4 / 1 / span 2 / 3; }", items,
		{{0, 0, 600, 50}, {400, 50, 200, 50}, {0, 150, 400, 100}});
	CheckGrid("grid-template-rows: 40px 40px; grid-auto-columns: 100px; grid-auto-flow: column;", "", items,
		{{0, 0, 100, 40}, {0, 40, 100, 40}, {100, 0, 100, 40}});
	CheckGrid("grid-template-columns: [left] 100px [middle] 200px [right];  grid-auto-rows: 10px;",
		"#a { grid-column: middle; } #b { grid-column: left / right; }", items, {{100, 0, 200, 10}, {0, 10, 300, 10}, {0, 20, 100, 10}});
	CheckGrid(three_columns, "#a { order: 2; } #b { order: 1; }", items, {{400, 0, 200, 50}, {200, 0, 200, 50}, {0, 0, 200, 50}});
}

TEST_CASE("GridFormatting.areas")
{
	const String items = "<div id='header'/><div id='side'/><div id='main'/>";
	const String areas = "#header { grid-area: header; } #side { grid-area: side; } #main { grid-area: main; }";
	const Vector<ExpectedBox> expected = {{0, 0, 600, 50}, {0, 50, 150, 200}, {150, 50, 450, 200}};

	CheckGrid("grid-template-columns: 150px 1fr; grid-template-rows: 50px 200px; grid-template-areas: \"header header\" \"side main\";", areas, items,
		expected);
	CheckGrid("grid-template: \"header header\" 50px \"side main\" 200px / 150px 1fr;", areas, items, expected);
	CheckGrid("grid-template: 50px 200px / 150px 1fr;", "#header { grid-column: 1 / 3; }", items, expected);
}

TEST_CASE("GridFormatting.alignment")
{
	const String items = "<div id='a'/><div id='b'/>";
	const String size = "#a, #b { width: 40px; height: 20px; }";
	const String tracks = "grid-template-columns: 200px 200px; grid-template-rows: 100px;";

	CheckGrid(tracks + "place-items: center;", size, items, {{80, 40, 40, 20}, {280, 40, 40, 20}});
	CheckGrid(tracks, size + "#a { justify-self: end; align-self: end; } #b { margin: auto; }", items, {{160, 80, 40, 20}, {280, 40, 40, 20}});
	CheckGrid(tracks + "justify-content: center;", size, items, {{100, 0, 40, 20}, {300, 0, 40, 20}});
	CheckGrid(tracks + "justify-content: space-between; height: 300px; align-content: end;", size, items, {{0, 200, 40, 20}, {400, 200, 40, 20}});
	CheckGrid(tracks + "justify-items: end;", "#a { padding: 5px; border-width: 1px; width: 40px; height: 20px; margin: 3px; } #b { width: 50%; }",
		items, {{145, 3, 52, 32}, {300, 0, 100, 100}});
}

TEST_CASE("GridFormatting.content_sized_rows")
{
	const String nested = "<div id='a'><div style='height: 30px'/></div><div id='b'><div style='height: 70px'/></div>";

	CheckGrid("grid-template-columns: 1fr 1fr;", "", nested, {{0, 0, 300, 70}, {300, 0, 300, 70}});
	CheckGrid("grid-template-columns: 1fr; height: 200px; grid-template-rows: auto 1fr;", "", nested, {{0, 0, 600, 30}, {0, 30, 600, 170}});
	CheckGrid("grid-template-columns: 1fr; height: 90px; grid-template-rows: auto 1fr;", "#b { overflow: hidden; }", nested,
		{{0, 0, 600, 30}, {0, 30, 600, 60}});
	CheckGrid("grid-template-columns: 1fr; height: 200px;", "", nested, {{0, 0, 600, 80}, {0, 80, 600, 120}});
	CheckGrid("grid-template-columns: 100px; min-height: 300px; grid-template-rows: 1fr 2fr;", "", nested, {{0, 0, 100, 100}, {0, 100, 100, 200}});
}

TEST_CASE("GridFormatting.shrink_to_fit")
{
	CheckGrid("width: auto; position: absolute; grid-template-columns: auto auto; gap: 10px;", "",
		"<div><div style='width: 120px; height: 10px'/></div><div><div style='width: 60px; height: 10px'/></div>",
		{{0, 0, 120, 10}, {130, 0, 60, 10}});
}

static const String document_text_items_rml = R"(
<rml>
<head>
	<style>
		body { left: 0; top: 0; width: 300px; height: 200px; font-family: LatoLatin; font-size: 20px; }
		#row { display: flex; align-items: flex-start; width: 300px; line-height: 30px; }
		#icon { display: block; width: 50px; height: 10px; flex-shrink: 0; }
		b { display: block; }
	</style>
</head>
<body>
	<div id="row"><div id="icon"/>loose <b id="bold">text</b> which is long enough to continue on the following lines</div>
</body>
</rml>
)";

TEST_CASE("TextFormatting.loose_text_in_flex")
{
	Context* context = TestsShell::GetContext();
	REQUIRE(context);
	ElementDocument* document = context->LoadDocumentFromMemory(document_text_items_rml);
	REQUIRE(document);
	document->Show();
	TestsShell::RenderLoop();

	Element* row = document->GetElementById("row");
	REQUIRE(row->GetNumChildren() == 4);
	Element* loose = row->GetChild(1);
	Element* bold = row->GetChild(2);
	Element* rest = row->GetChild(3);
	CHECK(loose->GetAbsoluteLeft() == 50.f);
	CHECK(loose->GetClientWidth() > 20.f);
	CHECK(loose->GetClientHeight() == 30.f);
	CHECK(bold->GetAbsoluteLeft() == doctest::Approx(loose->GetAbsoluteLeft() + loose->GetClientWidth()));
	CHECK(bold->GetClientWidth() > 20.f);
	CHECK(rest->GetClientHeight() >= 60.f);
	CHECK(row->GetClientHeight() == rest->GetClientHeight());

	context->ProcessMouseMove(55, 10, 0);
	CHECK(context->GetHoverElement() == row);

	document->Close();
	TestsShell::ShutdownShell();
}
