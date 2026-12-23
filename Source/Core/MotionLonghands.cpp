#include "MotionLonghands.h"
#include "../../Include/RmlUi/Core/Math.h"
#include "../../Include/RmlUi/Core/Property.h"
#include "../../Include/RmlUi/Core/PropertyParser.h"
#include "../../Include/RmlUi/Core/StringUtilities.h"
#include "../../Include/RmlUi/Core/StyleSheetSpecification.h"
#include <algorithm>
#include <stdlib.h>

namespace Rml {

static constexpr PropertyId FIRST_ANIMATION = PropertyId::AnimationName;
static constexpr PropertyId LAST_ANIMATION = PropertyId::AnimationPlayState;
static constexpr PropertyId FIRST_TRANSITION = PropertyId::TransitionProperty;
static constexpr PropertyId LAST_TRANSITION = PropertyId::TransitionTimingFunction;

static bool ContainsAny(const PropertyIdSet& properties, PropertyId first, PropertyId last)
{
	for (int id = (int)first; id <= (int)last; id++)
	{
		if (properties.Contains((PropertyId)id))
			return true;
	}
	return false;
}

bool HasAnimationLonghand(const PropertyIdSet& properties)
{
	return ContainsAny(properties, FIRST_ANIMATION, LAST_ANIMATION);
}

bool HasTransitionLonghand(const PropertyIdSet& properties)
{
	return ContainsAny(properties, FIRST_TRANSITION, LAST_TRANSITION);
}

static Tween ParseTween(const String& name)
{
	Property property;
	if (!StyleSheetSpecification::GetParser("animation")->ParseValue(property, "x 1s " + name, {}))
		return {};
	return property.value.GetReference<AnimationList>()[0].tween;
}

class Longhands {
public:
	Longhands(PropertyId first, PropertyId last, const GetLonghand& get_longhand) : first(first)
	{
		for (int id = (int)first; id <= (int)last; id++)
		{
			StringList list;
			StringUtilities::ExpandString(list, get_longhand((PropertyId)id), ',', '(', ')');
			has_any |= !list.empty();
			lists.push_back(std::move(list));
		}
	}

	bool HasAny() const { return has_any; }
	const StringList& GetList(PropertyId id) const { return lists[(int)id - (int)first]; }

	const String* Find(PropertyId id, size_t index) const
	{
		const StringList& list = GetList(id);
		return list.empty() ? nullptr : &list[index % list.size()];
	}

private:
	PropertyId first;
	Vector<StringList> lists;
	bool has_any = false;
};

bool ApplyAnimationLonghands(AnimationList& list, const GetLonghand& get_longhand)
{
	const Longhands longhands(FIRST_ANIMATION, LAST_ANIMATION, get_longhand);
	if (!longhands.HasAny())
		return false;

	const StringList& names = longhands.GetList(PropertyId::AnimationName);
	if (names.size() == 1 && names[0] == "none")
	{
		list.clear();
		return true;
	}
	if (!names.empty())
		list.resize(names.size());

	for (size_t i = 0; i < list.size(); i++)
	{
		Animation& animation = list[i];
		if (const String* name = longhands.Find(PropertyId::AnimationName, i))
			animation.name = *name;
		if (const String* duration = longhands.Find(PropertyId::AnimationDuration, i))
			animation.duration = (float)atof(duration->c_str());
		if (const String* delay = longhands.Find(PropertyId::AnimationDelay, i))
			animation.delay = (float)atof(delay->c_str());
		if (const String* tween = longhands.Find(PropertyId::AnimationTimingFunction, i))
			animation.tween = ParseTween(*tween);
		if (const String* count = longhands.Find(PropertyId::AnimationIterationCount, i))
			animation.num_iterations = (*count == "infinite" ? -1 : Math::Max(atoi(count->c_str()), 1));
		if (const String* direction = longhands.Find(PropertyId::AnimationDirection, i))
		{
			animation.alternate = StringUtilities::StartsWith(*direction, "alternate");
			animation.reverse = StringUtilities::EndsWith(*direction, "reverse");
		}
		if (const String* fill = longhands.Find(PropertyId::AnimationFillMode, i))
			animation.fill_forwards = (*fill == "forwards" || *fill == "both");
		if (const String* state = longhands.Find(PropertyId::AnimationPlayState, i))
			animation.paused = (*state == "paused");
	}
	list.erase(std::remove_if(list.begin(), list.end(), [](const Animation& it) { return it.duration <= 0.f; }), list.end());
	return true;
}

bool ApplyTransitionLonghands(TransitionList& list, const GetLonghand& get_longhand)
{
	const Longhands longhands(FIRST_TRANSITION, LAST_TRANSITION, get_longhand);
	if (!longhands.HasAny())
		return false;

	const StringList& names = longhands.GetList(PropertyId::TransitionProperty);
	if (!names.empty() || (list.transitions.empty() && !longhands.GetList(PropertyId::TransitionDuration).empty()))
	{
		TransitionList renamed(false, false, {});
		for (size_t i = 0; i < Math::Max(names.size(), size_t(1)); i++)
		{
			Property property;
			const String name = (names.empty() ? String("all") : names[i]);
			if (!StyleSheetSpecification::GetParser("transition")->ParseValue(property, name + " 1s", {}))
				continue;
			const TransitionList& parsed = property.value.GetReference<TransitionList>();
			renamed.all |= parsed.all;
			renamed.none |= parsed.none;
			for (Transition transition : parsed.transitions)
			{
				const Transition& base = (list.transitions.empty() ? Transition{} : list.transitions[i % list.transitions.size()]);
				transition.tween = base.tween;
				transition.duration = base.duration;
				transition.delay = base.delay;
				if (const String* duration = longhands.Find(PropertyId::TransitionDuration, i))
					transition.duration = (float)atof(duration->c_str());
				if (const String* delay = longhands.Find(PropertyId::TransitionDelay, i))
					transition.delay = (float)atof(delay->c_str());
				if (const String* tween = longhands.Find(PropertyId::TransitionTimingFunction, i))
					transition.tween = ParseTween(*tween);
				if (transition.duration > 0.f)
					renamed.transitions.push_back(transition);
			}
		}
		renamed.none |= renamed.transitions.empty();
		list = std::move(renamed);
		return true;
	}

	for (size_t i = 0; i < list.transitions.size(); i++)
	{
		Transition& transition = list.transitions[i];
		if (const String* duration = longhands.Find(PropertyId::TransitionDuration, i))
			transition.duration = (float)atof(duration->c_str());
		if (const String* delay = longhands.Find(PropertyId::TransitionDelay, i))
			transition.delay = (float)atof(delay->c_str());
		if (const String* tween = longhands.Find(PropertyId::TransitionTimingFunction, i))
			transition.tween = ParseTween(*tween);
	}
	return true;
}

} // namespace Rml
