#pragma once

#include "../../../Include/RmlUi/Core/Types.h"

namespace Rml::Scss {

/**
    Collects the resulting rules, and writes them as plain RCSS. Declarations stay on their original line, so that any later warnings refer to the
    right place in the source.
 */
class Sheet {
public:
	void AddDeclaration(const String& media, const StringList& selectors, const String& declaration, int line);
	void AddBlock(const String& media, const String& head, const Sheet& contents, int line);

	/// Applies the rules of the target selector to other selectors as well.
	void Extend(const String& target, const StringList& selectors);

	String Write(int first_line = 1) const;

private:
	struct Line {
		int number;
		String text;
	};
	struct Rule {
		String media;
		StringList selectors;
		Vector<Line> lines;
		bool is_block;
	};
	struct Extension {
		String target;
		StringList selectors;
	};

	StringList GetExtendedSelectors(const StringList& selectors) const;

	Vector<Rule> rules;
	Vector<Extension> extensions;
};

} // namespace Rml::Scss
