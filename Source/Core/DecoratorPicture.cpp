#include "DecoratorPicture.h"
#include "../../Include/RmlUi/Core/ComputedValues.h"
#include "../../Include/RmlUi/Core/Element.h"
#include "../../Include/RmlUi/Core/ElementUtilities.h"
#include "../../Include/RmlUi/Core/Geometry.h"
#include "../../Include/RmlUi/Core/PropertyDefinition.h"
#include "../../Include/RmlUi/Core/PropertyDictionary.h"
#include "../../Include/RmlUi/Core/RenderManager.h"
#include "ImageLayer.h"

namespace Rml {

struct PictureElementData {
	Geometry geometry;
	Texture texture;
};

DecoratorPicture::DecoratorPicture(Texture texture, Texture pixelated_texture)
{
	AddTexture(texture);
	AddTexture(pixelated_texture);
}

DecoratorDataHandle DecoratorPicture::GenerateElementData(Element* element, BoxArea paint_area) const
{
	ImageLayer layer;
	layer.clip_area = paint_area;
	layer.origin_area = paint_area;
	const Vector2f size = layer.ResolveSize(element, GetImageSize(element));

	Mesh mesh;
	layer.GenerateMesh(mesh, element, size, true, Colourb(255).ToPremultiplied(element->GetComputedValues().opacity()));
	return GenerateImageData(element, std::move(mesh), size);
}

void DecoratorPicture::ReleaseElementData(DecoratorDataHandle element_data) const
{
	delete reinterpret_cast<PictureElementData*>(element_data);
}

void DecoratorPicture::RenderElement(Element* element, DecoratorDataHandle element_data) const
{
	const PictureElementData* data = reinterpret_cast<PictureElementData*>(element_data);
	data->geometry.Render(element->GetAbsoluteOffset(BoxArea::Border), data->texture);
}

Vector2f DecoratorPicture::GetImageSize(Element* element) const
{
	return Vector2f(GetTexture(0).GetDimensions()) * ElementUtilities::GetDensityIndependentPixelRatio(element);
}

DecoratorDataHandle DecoratorPicture::GenerateImageData(Element* element, Mesh mesh, Vector2f image_size) const
{
	constexpr int Pixelated = 1;
	const Property* rendering = element->GetProperty(PropertyId::ImageRendering);
	const Texture texture = GetTexture(rendering && rendering->Get<int>() == Pixelated ? 1 : 0);

	// Keep away from the edges of the texture where the image does not repeat, otherwise we could see parts of the opposite edge.
	const Vector2f inset = Vector2f(0.5f) / Math::Max(Vector2f(texture.GetDimensions()), Vector2f(1.f));
	Vector2f tex_coord_max;
	for (Vertex& vertex : mesh.vertices)
	{
		vertex.tex_coord = vertex.tex_coord / image_size;
		tex_coord_max = Math::Max(tex_coord_max, vertex.tex_coord);
	}
	for (Vertex& vertex : mesh.vertices)
	{
		for (int axis = 0; axis < 2; axis++)
		{
			if (tex_coord_max[axis] < 1.001f)
				vertex.tex_coord[axis] = Math::Clamp(vertex.tex_coord[axis], inset[axis], 1.f - inset[axis]);
		}
	}

	auto* data = new PictureElementData{element->GetRenderManager()->MakeGeometry(std::move(mesh)), texture};
	return reinterpret_cast<DecoratorDataHandle>(data);
}

DecoratorPictureInstancer::DecoratorPictureInstancer()
{
	source_id = RegisterProperty("source", "").AddParser("string").GetId();
	RegisterShorthand("decorator", "source", ShorthandType::FallThrough);
}

SharedPtr<Decorator> DecoratorPictureInstancer::InstanceDecorator(const String& /*name*/, const PropertyDictionary& properties,
	const DecoratorInstancerInterface& instancer_interface)
{
	const String source = properties.GetProperty(source_id)->Get<String>();
	return MakeShared<DecoratorPicture>(instancer_interface.GetTexture(source), instancer_interface.GetTexture(source + ".pixelated"));
}

} // namespace Rml
