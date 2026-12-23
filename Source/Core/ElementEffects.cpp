#include "ElementEffects.h"
#include "../../Include/RmlUi/Core/ComputedValues.h"
#include "../../Include/RmlUi/Core/Decorator.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/ElementDocument.h"
#include "../../Include/RmlUi/Core/ElementText.h"
#include "../../Include/RmlUi/Core/ElementUtilities.h"
#include "../../Include/RmlUi/Core/Filter.h"
#include "../../Include/RmlUi/Core/MeshUtilities.h"
#include "../../Include/RmlUi/Core/Profiling.h"
#include "../../Include/RmlUi/Core/PropertyDefinition.h"
#include "../../Include/RmlUi/Core/PropertyParser.h"
#include "../../Include/RmlUi/Core/PropertySpecification.h"
#include "../../Include/RmlUi/Core/StyleSheet.h"
#include "../../Include/RmlUi/Core/StyleSheetSpecification.h"
#include "ElementStyle.h"
#include "FilterColor.h"
#include "ImageLayer.h"
#include <algorithm>

namespace Rml {

ElementEffects::ElementEffects(Element* _element) : element(_element) {}

ElementEffects::~ElementEffects()
{
	ReleaseEffects();
}

void ElementEffects::InstanceEffects()
{
	if (!effects_dirty)
		return;

	effects_dirty = false;
	effects_data_dirty = true;

	RMLUI_ZoneScopedC(0xB22222);
	ReleaseEffects();

	RenderManager* render_manager = element->GetRenderManager();
	if (!render_manager)
	{
		RMLUI_ERRORMSG("Decorators are being instanced before a render manager is available. Is this element attached to the document?");
		return;
	}

	const ComputedValues& computed = element->GetComputedValues();

	const ElementStyle* style = element->GetStyle();
	if (computed.has_decorator() || computed.has_mask_image() || element->GetLocalProperty(PropertyId::BackgroundImage) ||
		element->GetLocalProperty(PropertyId::BorderImage))
	{
		const StyleSheet* style_sheet = element->GetStyleSheet();
		if (!style_sheet)
			return;

		// In order from the topmost to the bottommost layer.
		for (const auto id : {PropertyId::BorderImage, PropertyId::Decorator, PropertyId::BackgroundImage, PropertyId::MaskImage})
		{
			const Property* property = style->GetLocalPropertyWithResolvedVariables(id);
			if (!property)
				continue;

			Property border_image_property;
			const PropertySource* source = property->source.get();
			if (id == PropertyId::BorderImage)
			{
				BorderImage border_image;
				if (!border_image.Parse(property->Get<String>()) ||
					!StyleSheetSpecification::GetParser("decorator")->ParseValue(border_image_property, border_image.source, {}))
					continue;
				property = &border_image_property;
			}

			if (property->unit != Unit::DECORATOR)
				continue;

			DecoratorsPtr decorators_ptr = property->Get<DecoratorsPtr>();
			if (!decorators_ptr)
				continue;

			PropertySource document_source("", 0, "");
			if (!source)
			{
				if (ElementDocument* document = element->GetOwnerDocument())
				{
					document_source.path = document->GetSourceURL();
					source = &document_source;
				}
			}

			const DecoratorPtrList& decorator_list = style_sheet->InstanceDecorators(*render_manager, *decorators_ptr, source);
			RMLUI_ASSERT(decorator_list.empty() || decorator_list.size() == decorators_ptr->list.size());

			DecoratorEntryList& decorators_target = (id == PropertyId::MaskImage ? mask_images : decorators);
			decorators_target.reserve(decorators_target.size() + decorators_ptr->list.size());

			for (size_t i = 0; i < decorator_list.size() && i < decorators_ptr->list.size(); i++)
			{
				const SharedPtr<const Decorator>& decorator = decorator_list[i];
				if (decorator)
				{
					DecoratorEntry entry = {};
					entry.decorator = decorator;
					entry.paint_area = decorators_ptr->list[i].paint_area;
					entry.source = id;
					entry.index = (int)i;
					const bool is_placed_image = (id != PropertyId::Decorator && decorator->IsImage());
					if (entry.paint_area == BoxArea::Auto && !is_placed_image)
						entry.paint_area = (id == PropertyId::MaskImage ? BoxArea::Border : BoxArea::Padding);

					decorators_target.push_back(std::move(entry));
				}
			}
		}
	}

	if (computed.has_filter() || computed.has_backdrop_filter())
	{
		for (const auto id : {PropertyId::Filter, PropertyId::BackdropFilter})
		{
			const Property* property = element->GetStyle()->GetLocalPropertyWithResolvedVariables(id);
			if (!property || property->unit != Unit::FILTER)
				continue;

			FiltersPtr filters_ptr = property->Get<FiltersPtr>();
			if (!filters_ptr)
				continue;

			FilterEntryList& list = (id == PropertyId::Filter ? filters : backdrop_filters);
			list.reserve(filters_ptr->list.size());

			for (const FilterDeclaration& declaration : filters_ptr->list)
			{
				SharedPtr<const Filter> filter = declaration.instancer->InstanceFilter(declaration.type, declaration.properties);
				if (filter)
				{
					list.push_back({std::move(filter), CompiledFilter{}});
				}
				else
				{
					const auto& source = property->source;
					Log::Message(Log::LT_WARNING, "Filter '%s' in '%s' could not be instanced, declared at %s:%d", declaration.type.c_str(),
						filters_ptr->value.c_str(), source ? source->path.c_str() : "", source ? source->line_number : -1);
				}
			}
		}
	}

	if (const Property* blend_mode = style->GetLocalPropertyWithResolvedVariables(PropertyId::MixBlendMode))
	{
		if (blend_mode->Get<int>() != FilterBlend::Normal)
			filters.push_back({MakeShared<FilterBlend>(blend_mode->Get<int>()), CompiledFilter{}});
	}
}

// Returns the value for the given layer of a comma-separated list, repeating the list if there are more layers than values.
static String GetLayerValue(Element* element, PropertyId id, int index, const char* default_value)
{
	StringList values;
	StringUtilities::ExpandString(values, element->GetStyle()->GetLocalString(id), ',', '(', ')');
	return values.empty() ? default_value : values[size_t(index) % values.size()];
}

static BoxArea GetLayerArea(Element* element, PropertyId id, int index)
{
	const String area = GetLayerValue(element, id, index, "padding-box");
	return area == "border-box" ? BoxArea::Border : area == "content-box" ? BoxArea::Content : BoxArea::Padding;
}

void ElementEffects::GenerateImageData(DecoratorEntry& entry)
{
	const Decorator& image = *entry.decorator;
	const float opacity = element->GetComputedValues().opacity();
	const Vector2f natural_size = image.GetImageSize(element);
	const bool is_mask = (entry.source == PropertyId::MaskImage);

	Mesh mesh;
	Vector2f image_size;
	if (entry.source == PropertyId::BorderImage)
	{
		BorderImage border_image;
		border_image.Parse(element->GetStyle()->GetLocalString(PropertyId::BorderImage));
		image_size = (natural_size.x > 0.f ? natural_size : border_image.GetAreaSize(element));
		border_image.GenerateMesh(mesh, element, image_size, Colourb(255, 255, 255).ToPremultiplied(opacity));
	}
	else
	{
		ImageLayer layer;
		layer.size = GetLayerValue(element, is_mask ? PropertyId::MaskSize : PropertyId::BackgroundSize, entry.index, "auto");
		layer.position = GetLayerValue(element, is_mask ? PropertyId::MaskPosition : PropertyId::BackgroundPosition, entry.index, "0% 0%");
		layer.repeat = GetLayerValue(element, is_mask ? PropertyId::MaskRepeat : PropertyId::BackgroundRepeat, entry.index, "repeat");
		if (entry.paint_area != BoxArea::Auto)
			layer.clip_area = layer.origin_area = entry.paint_area;
		else if (is_mask)
			layer.clip_area = layer.origin_area = BoxArea::Border;
		else
		{
			layer.clip_area = GetLayerArea(element, PropertyId::BackgroundClip, entry.index);
			layer.origin_area = GetLayerArea(element, PropertyId::BackgroundOrigin, entry.index);
		}

		Colourb color(255, 255, 255);
		if (!is_mask)
		{
			if (const Property* tint = element->GetStyle()->GetLocalPropertyWithResolvedVariables(PropertyId::BackgroundTint))
				color = tint->Get<Colourb>();
			entry.clips_to_text = (GetLayerValue(element, PropertyId::BackgroundClip, entry.index, "") == "text");

			Property blend_mode;
			const String blend_value = GetLayerValue(element, PropertyId::BackgroundBlendMode, entry.index, "normal");
			StyleSheetSpecification::GetPropertySpecification().GetProperty(PropertyId::MixBlendMode)->ParseValue(blend_mode, blend_value);
			entry.blend_filter = {};
			if (blend_mode.unit == Unit::KEYWORD && blend_mode.Get<int>() != FilterBlend::Normal)
				entry.blend_filter = FilterBlend(blend_mode.Get<int>()).CompileFilter(element);
		}
		image_size = layer.ResolveSize(element, natural_size);
		layer.GenerateMesh(mesh, element, image_size, natural_size.x > 0.f, color.ToPremultiplied(opacity));
	}

	entry.decorator_data = Decorator::INVALID_DECORATORDATAHANDLE;
	if (!mesh.indices.empty())
		entry.decorator_data = image.GenerateImageData(element, std::move(mesh), image_size);
}

void ElementEffects::ReloadEffectsData()
{
	if (effects_data_dirty)
	{
		effects_data_dirty = false;

		bool decorator_data_failed = false;
		for (DecoratorEntryList* list : {&decorators, &mask_images})
		{
			for (DecoratorEntry& decorator : *list)
			{
				const DecoratorDataHandle old_data = decorator.decorator_data;

				if (decorator.source != PropertyId::Decorator && decorator.decorator->IsImage())
				{
					GenerateImageData(decorator);
				}
				else
				{
					decorator.decorator_data = decorator.decorator->GenerateElementData(element, decorator.paint_area);
					if (!decorator.decorator_data)
						decorator_data_failed = true;
				}

				// Release old element data after generating new data, so that the decorator can reuse any cache.
				if (old_data)
					decorator.decorator->ReleaseElementData(old_data);
			}
		}

		if (decorator_data_failed)
			Log::Message(Log::LT_WARNING, "Could not generate decorator element data: %s", element->GetAddress().c_str());

		text_background_color = {};
		const Colourb background_color = element->GetComputedValues().background_color();
		const String background_clip = element->GetStyle()->GetLocalString(PropertyId::BackgroundClip);
		if (background_color.alpha > 0 && StringUtilities::EndsWith(background_clip, "text"))
		{
			Mesh mesh;
			MeshUtilities::GenerateBackground(mesh, element->GetRenderBox(BoxArea::Border),
				background_color.ToPremultiplied(element->GetComputedValues().opacity()));
			text_background_color = element->GetRenderManager()->MakeGeometry(std::move(mesh));
		}

		bool filter_compile_failed = false;
		for (FilterEntryList* list : {&filters, &backdrop_filters})
		{
			for (FilterEntry& filter : *list)
			{
				filter.compiled = filter.filter->CompileFilter(element);
				if (!filter.compiled)
					filter_compile_failed = true;
			}
		}

		if (filter_compile_failed)
			Log::Message(Log::LT_WARNING, "Could not compile filter on element: %s", element->GetAddress().c_str());
	}
}

void ElementEffects::ReleaseEffects()
{
	for (DecoratorEntryList* list : {&decorators, &mask_images})
	{
		for (DecoratorEntry& decorator : *list)
		{
			if (decorator.decorator_data)
				decorator.decorator->ReleaseElementData(decorator.decorator_data);
		}
		list->clear();
	}

	filters.clear();
	backdrop_filters.clear();
}

static void RenderTextMask(Element* element)
{
	for (int i = 0; i < element->GetNumChildren(true); i++)
	{
		Element* child = element->GetChild(i);
		if (!child->IsVisible())
			continue;
		if (ElementText* text = rmlui_dynamic_cast<ElementText*>(child))
			text->RenderMask();
		else
			RenderTextMask(child);
	}
}

void ElementEffects::RenderDecorators()
{
	// Render the decorators attached to this element in its current state, from back to front for correct render order.
	RenderManager* render_manager = element->GetRenderManager();
	bool has_text_background = bool(text_background_color);
	size_t end = decorators.size();

	// Backgrounds only blend with each other. We can skip the extra layer when there is an opaque color below them, as nothing else is visible.
	const bool has_blending = std::any_of(decorators.begin(), decorators.end(), [](const DecoratorEntry& entry) { return bool(entry.blend_filter); });
	const bool is_isolated = has_blending && element->GetComputedValues().background_color().alpha < 255;
	if (is_isolated)
		render_manager->PushLayer();
	while (end > 0 || has_text_background)
	{
		size_t begin = end;
		while (begin > 0 && decorators[begin - 1].clips_to_text)
			begin--;
		if (begin < end || has_text_background)
		{
			RenderBackgroundInsideText(begin, end);
			has_text_background = false;
			end = begin;
			continue;
		}

		DecoratorEntry& decorator = decorators[--end];
		if (!decorator.decorator_data)
			continue;

		if (!decorator.blend_filter)
		{
			decorator.decorator->RenderElement(element, decorator.decorator_data);
			continue;
		}

		FilterHandleList filter_handles;
		decorator.blend_filter.AddHandleTo(filter_handles);
		render_manager->PushLayer();
		decorator.decorator->RenderElement(element, decorator.decorator_data);
		render_manager->CompositeLayers(render_manager->GetTopLayer(), render_manager->GetNextLayer(), BlendMode::Blend, filter_handles);
		render_manager->PopLayer();
	}

	if (is_isolated)
	{
		render_manager->CompositeLayers(render_manager->GetTopLayer(), render_manager->GetNextLayer(), BlendMode::Blend, {});
		render_manager->PopLayer();
	}
}

void ElementEffects::RenderBackgroundInsideText(size_t begin, size_t end)
{
	RenderManager* render_manager = element->GetRenderManager();
	const Rectanglei initial_scissor_region = render_manager->GetScissorRegion();

	Rectanglef region = Rectanglef::MakeInvalid();
	ElementUtilities::GetBoundingBox(region, element, BoxArea::Border);
	Math::ExpandToPixelGrid(region);
	render_manager->SetScissorRegion(Rectanglei(region).IntersectIfValid(initial_scissor_region));

	render_manager->PushLayer();
	if (text_background_color && end == decorators.size())
		text_background_color.Render(element->GetAbsoluteOffset(BoxArea::Border));
	for (size_t i = end; i-- > begin;)
	{
		if (decorators[i].decorator_data)
			decorators[i].decorator->RenderElement(element, decorators[i].decorator_data);
	}

	render_manager->PushLayer();
	RenderTextMask(element);
	CompiledFilter mask = render_manager->SaveLayerAsMaskImage();
	render_manager->PopLayer();

	FilterHandleList filter_handles;
	mask.AddHandleTo(filter_handles);
	render_manager->CompositeLayers(render_manager->GetTopLayer(), render_manager->GetNextLayer(), BlendMode::Blend, filter_handles);
	render_manager->PopLayer();
	render_manager->SetScissorRegion(initial_scissor_region);
}

static bool IsLuminanceMask(Element* element)
{
	enum class MaskMode { MatchSource, Alpha, Luminance };
	const Property* mode = element->GetStyle()->GetLocalPropertyWithResolvedVariables(PropertyId::MaskMode);
	return mode && mode->Get<MaskMode>() == MaskMode::Luminance;
}

void ElementEffects::RenderMaskImages()
{
	for (int i = (int)mask_images.size() - 1; i >= 0; i--)
	{
		DecoratorEntry& mask_image = mask_images[i];
		if (mask_image.decorator_data)
			mask_image.decorator->RenderElement(element, mask_image.decorator_data);
	}
}

void ElementEffects::RenderEffects(RenderStage render_stage)
{
	InstanceEffects();
	ReloadEffectsData();

	if (render_stage == RenderStage::Decoration)
		RenderDecorators();

	if (filters.empty() && backdrop_filters.empty() && mask_images.empty())
		return;

	RenderManager* render_manager = element->GetRenderManager();
	if (!render_manager)
		return;

	Rectanglei initial_scissor_region = render_manager->GetScissorRegion();

	auto ApplyClippingRegion = [this, &render_manager](PropertyId filter_id) {
		RMLUI_ASSERT(filter_id == PropertyId::Filter || filter_id == PropertyId::BackdropFilter);

		const bool force_clip_to_self_border_box = (filter_id == PropertyId::BackdropFilter);
		ElementUtilities::SetClippingRegion(element, force_clip_to_self_border_box);

		// Find the region being affected by the active filters and apply it as a scissor.
		Rectanglef filter_region = Rectanglef::MakeInvalid();
		ElementUtilities::GetBoundingBox(filter_region, element, force_clip_to_self_border_box ? BoxArea::Border : BoxArea::Auto);

		// The filter property may draw outside our normal clipping region due to ink overflow.
		if (filter_id == PropertyId::Filter)
		{
			for (const auto& filter : filters)
				filter.filter->ExtendInkOverflow(element, filter_region);
		}

		Math::ExpandToPixelGrid(filter_region);

		Rectanglei scissor_region = Rectanglei(filter_region).IntersectIfValid(render_manager->GetScissorRegion());
		render_manager->SetScissorRegion(scissor_region);
	};
	auto ApplyScissorRegionForBackdrop = [this, &render_manager]() {
		// Set the scissor region for backdrop drawing, which covers the element's border box plus any area we may need
		// to read from, such as any blur radius.
		Rectanglef filter_region = Rectanglef::MakeInvalid();
		ElementUtilities::GetBoundingBox(filter_region, element, BoxArea::Border);
		for (const auto& filter : backdrop_filters)
			filter.filter->ExtendInkOverflow(element, filter_region);
		Math::ExpandToPixelGrid(filter_region);
		render_manager->SetScissorRegion(Rectanglei(filter_region));
	};

	if (render_stage == RenderStage::Enter)
	{
		const LayerHandle backdrop_source_layer = render_manager->GetTopLayer();

		if (!filters.empty() || !mask_images.empty())
		{
			render_manager->PushLayer();
		}

		if (!backdrop_filters.empty())
		{
			const LayerHandle backdrop_destination_layer = render_manager->GetTopLayer();

			// @performance We strictly only need this temporary buffer when having to read from outside the element
			// boundaries, which currently only applies to blur and drop-shadow. Alternatively, we could avoid this
			// completely if we introduced a render interface API concept of different input and output clipping. That
			// is, we set a large input scissor to cover all input data, which can be used e.g. during blurring, and use
			// our small border-area-only clipping region for the composite layers output.
			ApplyScissorRegionForBackdrop();
			render_manager->PushLayer();
			const LayerHandle backdrop_temp_layer = render_manager->GetTopLayer();

			FilterHandleList filter_handles;
			for (auto& filter : backdrop_filters)
				filter.compiled.AddHandleTo(filter_handles);

			// Render the backdrop filters in the extended scissor region including any ink overflow.
			render_manager->CompositeLayers(backdrop_source_layer, backdrop_temp_layer, BlendMode::Blend, filter_handles);

			// Then composite the filter output to our destination while applying our clipping region, including any border-radius.
			ApplyClippingRegion(PropertyId::BackdropFilter);
			render_manager->CompositeLayers(backdrop_temp_layer, backdrop_destination_layer, BlendMode::Blend, {});
			render_manager->PopLayer();
			render_manager->SetScissorRegion(initial_scissor_region);
		}
	}
	else if (render_stage == RenderStage::Exit)
	{
		if (!filters.empty() || !mask_images.empty())
		{
			ApplyClippingRegion(PropertyId::Filter);

			CompiledFilter mask_image_filter;
			FilterHandleList filter_handles;
			filter_handles.reserve(filters.size() + (mask_images.empty() ? 0 : 1));

			for (auto& filter : filters)
				filter.compiled.AddHandleTo(filter_handles);

			if (!mask_images.empty())
			{
				render_manager->PushLayer();

				RenderMaskImages();
				if (IsLuminanceMask(element))
				{
					render_manager->PushLayer();
					FilterHandleList luminance_handles;
					CompiledFilter luminance_filter = render_manager->CompileFilter("luminance-to-alpha", {});
					luminance_filter.AddHandleTo(luminance_handles);
					render_manager->CompositeLayers(render_manager->GetNextLayer(), render_manager->GetTopLayer(), BlendMode::Blend,
						luminance_handles);
					mask_image_filter = render_manager->SaveLayerAsMaskImage();
					render_manager->PopLayer();
				}
				else
				{
					mask_image_filter = render_manager->SaveLayerAsMaskImage();
				}
				mask_image_filter.AddHandleTo(filter_handles);
				render_manager->PopLayer();
			}

			render_manager->CompositeLayers(render_manager->GetTopLayer(), render_manager->GetNextLayer(), BlendMode::Blend, filter_handles);
			render_manager->PopLayer();
			render_manager->SetScissorRegion(initial_scissor_region);
		}
	}
}

void ElementEffects::DirtyEffects()
{
	effects_dirty = true;
}

void ElementEffects::DirtyEffectsData()
{
	effects_data_dirty = true;
}

} // namespace Rml
