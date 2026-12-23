#include "../Common/TestsShell.h"
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <doctest.h>

using namespace Rml;

static const String document_generated_rml = R"(
<rml>
<head>
	<link type="text/rcss" href="/assets/rml.rcss"/>
	<style>
		body { left: 0; top: 0; width: 500px; height: 300px; font-family: LatoLatin; }
		#row { display: flex; width: 400px; height: 40px; }
		#item { flex: 1; }
		#row::before { content: ""; width: 30px; background: #f00; }
		#row::after { content: "\2192 " attr(unit); width: 50px; }
		#row.plain::before { content: none; }
		.quiet:before { content: "a\"b"; }
		* { max-height: 200px; }
	</style>
</head>
<body>
	<div id="row" unit="km"><div id="item"/></div>
	<p id="text" class="quiet">text</p>
</body>
</rml>
)";

static Element* FindGenerated(Element* element, const String& tag)
{
	for (int i = element->GetNumChildren(); i < element->GetNumChildren(true); i++)
	{
		if (element->GetChild(i)->GetTagName() == tag)
			return element->GetChild(i);
	}
	return nullptr;
}

static String GetText(Element* generated)
{
	ElementText* text = generated ? rmlui_dynamic_cast<ElementText*>(generated->GetFirstChild()) : nullptr;
	return text ? text->GetText() : "";
}

TEST_CASE("GeneratedContent")
{
	Context* context = TestsShell::GetContext();
	REQUIRE(context);
	ElementDocument* document = context->LoadDocumentFromMemory(document_generated_rml);
	REQUIRE(document);
	document->Show();
	TestsShell::RenderLoop();

	Element* row = document->GetElementById("row");
	Element* item = document->GetElementById("item");

	SUBCASE("layout")
	{
		CHECK(row->GetNumChildren() == 1);
		CHECK(row->GetFirstChild() == item);
		CHECK(item->GetAbsoluteLeft() == 30.f);
		CHECK(item->GetClientWidth() == 320.f);
		Element* after = FindGenerated(row, "::after");
		REQUIRE(after);
		CHECK(after->GetAbsoluteLeft() == 350.f);
		CHECK(!after->GetLocalProperty("max-height"));
	}

	SUBCASE("text")
	{
		CHECK(GetText(FindGenerated(row, "::before")) == "");
		CHECK(GetText(FindGenerated(row, "::after")) == "\xe2\x86\x92km");
		CHECK(GetText(FindGenerated(document->GetElementById("text"), "::before")) == "a\"b");
		row->SetAttribute("unit", "mi");
		TestsShell::RenderLoop();
		CHECK(GetText(FindGenerated(row, "::after")) == "\xe2\x86\x92mi");
	}

	SUBCASE("changing classes")
	{
		row->SetClass("plain", true);
		TestsShell::RenderLoop();
		CHECK(!FindGenerated(row, "::before"));
		CHECK(item->GetAbsoluteLeft() == 0.f);
		row->SetClass("plain", false);
		TestsShell::RenderLoop();
		CHECK(FindGenerated(row, "::before"));
		CHECK(item->GetAbsoluteLeft() == 30.f);
	}

	SUBCASE("mouse events go to the originating element")
	{
		context->ProcessMouseMove(10, 10, 0);
		CHECK(context->GetHoverElement() == row);
	}

	document->Close();
	TestsShell::ShutdownShell();
}
