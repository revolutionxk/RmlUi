#pragma once

#include "../../../Include/RmlUi/Core/Types.h"

namespace Rml::Scss {

struct SourceText {
	String source;
	String path;
	int line = 1;
};

struct Statement {
	String head;
	char end = '\0'; // Either ';', '{', '}', or null when there is nothing more to read.
	int line = 1;
};

/**
    Splits the source into statements and blocks, skipping any comments.
 */
class Reader {
public:
	explicit Reader(const SourceText& text) : text(text), line(text.line) {}

	/// Reads up to the next ';', '{', or '}'.
	Statement ReadStatement();
	/// Reads the contents of a block, after its opening brace has been read.
	SourceText ReadBlock();

	const String& GetPath() const { return text.path; }

private:
	bool SkipComment();
	void ReadPlainText(String& destination);
	void Advance();
	void AdvanceTo(size_t end);

	const SourceText& text;
	size_t index = 0;
	int line = 1;
};

} // namespace Rml::Scss
