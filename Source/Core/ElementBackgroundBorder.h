#pragma once

#include "../../Include/RmlUi/Core/CallbackTexture.h"
#include "../../Include/RmlUi/Core/CompiledFilterShader.h"
#include "../../Include/RmlUi/Core/Geometry.h"
#include "../../Include/RmlUi/Core/Types.h"

namespace Rml {

struct BoxShadowRenderable;

class ElementBackgroundBorder {
public:
	ElementBackgroundBorder();
	void Render(Element* element);

	void DirtyBackground();
	void DirtyBorder();

	Geometry* GetClipGeometry(Element* element, BoxArea clip_area);
	/// Returns the geometry of the 'clip-path' property, which is empty if the element is not clipped by any shape.
	Geometry* GetClipPathGeometry(Element* element);

private:
	enum class BackgroundType { BackgroundBorder, BoxShadowAndBackgroundBorder, ClipBorder, ClipPadding, ClipContent, ClipPath, Count };
	struct Background {
		Geometry geometry;
		Texture texture;
		SharedPtr<BoxShadowRenderable> box_shadow_and_background_border;
	};

	Background* GetBackground(BackgroundType type);
	Background& GetOrCreateBackground(BackgroundType type);
	void EraseBackground(BackgroundType type);

	struct Shadow {
		Geometry geometry;
		CompiledShader shader;
		bool above = false;
	};

	void GenerateGeometry(Element* element);
	// Returns false if the render interface is not able to draw them.
	bool GenerateShadows(Element* element, RenderManager& render_manager, float opacity);
	void RenderShadows(Vector2f offset, bool above);
	bool AddShadow(RenderManager& render_manager, const Mesh& mesh, const Dictionary& parameters, bool above);

	Vector<Shadow> shadows;

	bool background_dirty = false;
	bool border_dirty = false;

	StableMap<BackgroundType, Background> backgrounds;
};

} // namespace Rml
