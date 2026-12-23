#include "ElementPresence.h"
#include "../../Include/RmlUi/Core/Context.h"
#include "../../Include/RmlUi/Core/Core.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/SystemInterface.h"
#include "ControlledLifetimeResource.h"
#include <algorithm>

namespace Rml {

static constexpr double MAX_OUTRO_DURATION = 10.0;

struct ElementPresenceData {
	struct EnteringElement {
		Element* element;
		bool is_updated;
	};
	struct LeavingElement {
		Element* element;
		double deadline;
		bool is_updated;
	};

	bool intro_enabled = false;
	bool outro_enabled = false;
	Vector<EnteringElement> entering;
	Vector<LeavingElement> leaving;
};

static ControlledLifetimeResource<ElementPresenceData> presence_data;

static void RemoveFromParent(Element* element)
{
	if (Element* parent = element->GetParentNode())
		parent->RemoveChild(element);
}

void ElementPresence::Initialise()
{
	presence_data.InitializeIfEmpty();
}

void ElementPresence::Shutdown()
{
	presence_data.Shutdown();
}

void ElementPresence::EnablePseudoClass(const String& name)
{
	if (name == "intro")
		presence_data->intro_enabled = true;
	else if (name == "outro")
		presence_data->outro_enabled = true;
}

void ElementPresence::OnElementCreate(Element* element)
{
	if (!presence_data || !presence_data->intro_enabled || element->GetTagName() == "#text")
		return;
	element->SetPseudoClass("intro", true);
	presence_data->entering.push_back({element, false});
}

void ElementPresence::OnElementDestroy(Element* element)
{
	if (!presence_data)
		return;
	auto& entering = presence_data->entering;
	auto& leaving = presence_data->leaving;
	entering.erase(std::remove_if(entering.begin(), entering.end(), [element](const auto& entry) { return entry.element == element; }),
		entering.end());
	leaving.erase(std::remove_if(leaving.begin(), leaving.end(), [element](const auto& entry) { return entry.element == element; }), leaving.end());
}

void ElementPresence::BeforeUpdate(Context* context)
{
	auto& entering = presence_data->entering;
	for (size_t i = 0; i < entering.size();)
	{
		if (!entering[i].is_updated || entering[i].element->GetContext() != context)
		{
			i++;
			continue;
		}
		entering[i].element->SetPseudoClass("intro", false);
		entering.erase(entering.begin() + i);
	}

	// Removing an element may also destroy other elements in the list.
	const double time = GetSystemInterface()->GetElapsedTime();
	auto& leaving = presence_data->leaving;
	const auto FindFinished = [&] {
		return std::find_if(leaving.begin(), leaving.end(), [&](const ElementPresenceData::LeavingElement& entry) {
			return entry.is_updated && entry.element->GetContext() == context && (!entry.element->IsAnimating() || time > entry.deadline);
		});
	};
	for (auto it = FindFinished(); it != leaving.end(); it = FindFinished())
	{
		Element* element = it->element;
		leaving.erase(it);
		RemoveFromParent(element);
	}
}

void ElementPresence::AfterUpdate(Context* context)
{
	for (auto& entry : presence_data->entering)
		entry.is_updated |= (entry.element->GetContext() == context);
	for (auto& entry : presence_data->leaving)
		entry.is_updated |= (entry.element->GetContext() == context);
}

void ElementPresence::Remove(Element* element)
{
	auto& leaving = presence_data->leaving;
	if (!presence_data->outro_enabled || !element->GetContext() || element->GetTagName() == "#text")
	{
		RemoveFromParent(element);
		return;
	}
	if (std::any_of(leaving.begin(), leaving.end(), [element](const auto& entry) { return entry.element == element; }))
		return;

	element->SetPseudoClass("outro", true);
	element->SetProperty(PropertyId::PointerEvents, Property(Style::PointerEvents::None));
	leaving.push_back({element, GetSystemInterface()->GetElapsedTime() + MAX_OUTRO_DURATION, false});
}

} // namespace Rml
