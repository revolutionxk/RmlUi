#include "../Common/TestsInterface.h"
#include "../Common/TestsShell.h"
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <doctest.h>

using namespace Rml;

static const String document_presence_rml = R"(
<rml>
<head>
	<style>
		body { left: 0; top: 0; width: 500px; height: 300px; }
		div { display: block; width: 100px; height: 20px; transition: width 1s linear; }
		div:intro { width: 0px; }
		div:outro { width: 200px; }
		p { display: block; height: 10px; }
	</style>
</head>
<body><div/><p/></body>
</rml>
)";

TEST_CASE("ElementPresence")
{
	Context* context = TestsShell::GetContext();
	REQUIRE(context);
	TestsSystemInterface* system_interface = TestsShell::GetTestsSystemInterface();
	system_interface->SetManualTime(0.0);

	ElementDocument* document = context->LoadDocumentFromMemory(document_presence_rml);
	REQUIRE(document);
	document->Show();

	double time = 0.0;
	const auto Advance = [&](double duration) {
		for (const double end = time + duration - 1e-6; time < end;)
		{
			time += 0.05;
			system_interface->SetManualTime(time);
			context->Update();
		}
	};

	context->Update();
	Element* div = document->GetFirstChild();
	CHECK(div->GetClientWidth() == 0.f);
	CHECK(div->IsPseudoClassSet("intro"));

	Advance(0.5);
	CHECK(!div->IsPseudoClassSet("intro"));
	CHECK(div->GetClientWidth() > 20.f);
	CHECK(div->GetClientWidth() < 80.f);
	Advance(1.0);
	CHECK(div->GetClientWidth() == 100.f);

	div->RemoveWithOutro();
	CHECK(document->GetNumChildren() == 2);
	Advance(0.5);
	CHECK(document->GetNumChildren() == 2);
	CHECK(div->GetClientWidth() > 120.f);
	Advance(1.0);
	CHECK(document->GetNumChildren() == 1);

	document->GetFirstChild()->RemoveWithOutro();
	Advance(0.1);
	CHECK(document->GetNumChildren() == 0);

	document->Close();
	TestsShell::ShutdownShell();
}
