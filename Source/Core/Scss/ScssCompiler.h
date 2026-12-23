#pragma once

#include "../../../Include/RmlUi/Core/Types.h"
#include "ScssExpression.h"
#include "ScssReader.h"
#include "ScssSheet.h"
#include "ScssValue.h"

namespace Rml::Scss {

/**
    Translates SCSS to plain RCSS. Since RCSS is valid SCSS, this can be used on any style sheet.
 */
class Compiler final : private ExpressionInterface {
public:
	/// Loads the contents of a file, returns false if it does not exist.
	using LoadFile = Function<bool(const String& path, String& contents)>;

	explicit Compiler(LoadFile load_file);
	~Compiler();

	String Compile(const String& source, const String& path, int first_line = 1);

private:
	struct Scope;
	struct Parameter;
	struct Routine;
	struct Content;
	struct Module;
	struct Place;

	void Run(const SourceText& text, const Place& place, Scope& scope);
	void RunBlock(const Statement& statement, Reader& reader, const Place& place, Scope& scope);
	void RunLine(const Statement& statement, const Place& place, Scope& scope);
	void RunRule(const Statement& statement, const SourceText& block, const Place& place, Scope& scope);
	void RunNestedProperties(const Statement& statement, const SourceText& block, const Place& place, Scope& scope);

	void RunFor(const String& header, const SourceText& block, const Place& place, Scope& scope);
	void RunEach(const String& header, const SourceText& block, const Place& place, Scope& scope);
	void RunWhile(const String& header, const SourceText& block, const Place& place, Scope& scope);

	void Define(UnorderedMap<String, Routine>& routines, const String& header, SourceText body, Scope& scope);
	void Include(const String& header, const SourceText* block, const Place& place, Scope& scope);
	void RunContent(const String& header, const Place& place, Scope& scope);
	void Bind(const Routine& routine, const Arguments& arguments, Scope& local);

	void Import(const String& names, const Place& place, Scope& scope);
	void Use(const String& header, bool is_forward, const Place& place, Scope& scope);
	bool FindFile(SourceText& file, const String& name) const;

	void Assign(const String& header, Scope& scope);
	void Declare(const String& name, const String& value, const Place& place, Scope& scope);

	String Interpolate(const String& text, Scope& scope);
	String EvaluateQuery(const String& text, Scope& scope);
	Value Evaluate(const String& text, Scope& scope);
	Arguments EvaluateArguments(const String& text, Scope& scope);

	Routine* FindRoutine(const String& name, UnorderedMap<String, Routine> Module::* routines) const;
	String ResolveFunctionName(const String& name) const;

	const Value* FindVariable(const String& name) override;
	bool HasFunction(const String& name) override;
	bool CallFunction(Value& result, const String& name, const Arguments& arguments) override;

	template <typename... Args>
	void Warn(const char* format, const Args&... args) const;

	LoadFile load_file;
	UnorderedMap<String, UniquePtr<Module>> modules;
	Module* module = nullptr;

	StringList open_files;
	int current_line = 1; // For any warnings, in the file on top.
	int output_line = 1;  // The current line of the main file.
	int depth = 0;

	// The scope and selectors used while evaluating an expression.
	Scope* expression_scope = nullptr;
	Value parent_selector;

	// Set as soon as a function has returned, which prevents any further statements from running.
	bool has_returned = false;
	Value returned_value;
};

} // namespace Rml::Scss
