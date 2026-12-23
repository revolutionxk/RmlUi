#pragma once

#include "../../Include/RmlUi/Core/Decorator.h"
#include "../../Include/RmlUi/Core/ID.h"

namespace Rml {

/**
    A plain image, placed by the properties of the background or mask it is used in.

    CSS usage:
    background-image: url( <src> );
 */
class DecoratorPicture : public Decorator {
public:
	DecoratorPicture(Texture texture, Texture pixelated_texture);

	DecoratorDataHandle GenerateElementData(Element* element, BoxArea paint_area) const override;
	void ReleaseElementData(DecoratorDataHandle element_data) const override;
	void RenderElement(Element* element, DecoratorDataHandle element_data) const override;

	bool IsImage() const override { return true; }
	Vector2f GetImageSize(Element* element) const override;
	DecoratorDataHandle GenerateImageData(Element* element, Mesh mesh, Vector2f image_size) const override;
};

class DecoratorPictureInstancer : public DecoratorInstancer {
public:
	DecoratorPictureInstancer();

	SharedPtr<Decorator> InstanceDecorator(const String& name, const PropertyDictionary& properties,
		const DecoratorInstancerInterface& instancer_interface) override;

private:
	PropertyId source_id;
};

} // namespace Rml
