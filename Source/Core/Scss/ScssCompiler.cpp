#include "ScssCompiler.h"
#include "../../../Include/RmlUi/Core/Log.h"
#include "../../../Include/RmlUi/Core/StringUtilities.h"
#include "../ValueList.h"
#include "ScssFunctions.h"
#include <algorithm>
#include <ctype.h>

namespace Rml::Scss {

static constexpr int MAX_DEPTH = 100;
static constexpr int MAX_ITERATIONS = 100'000;

struct Compiler::Scope {
	Scope* outer = nullptr;
	UnorderedMap<String, Value> variables;

	Scope& GetGlobal() { return outer ? outer->GetGlobal() : *this; }
	const Value* Find(const String& name) const
	{
		const auto it = variables.find(name);
		return it != variables.end() ? &it->second : outer ? outer->Find(name) : nullptr;
	}
	// Variables are assigned where they were first declared, except that global variables are shadowed by new local ones.
	void Assign(const String& name, Value value)
	{
		for (Scope* scope = this; scope->outer; scope = scope->outer)
		{
			const auto it = scope->variables.find(name);
			if (it != scope->variables.end())
			{
				it->second = std::move(value);
				return;
			}
		}
		variables[name] = std::move(value);
	}
};

struct Compiler::Parameter {
	String name;
	String default_value;
	bool takes_rest = false;
};

// A mixin or a function.
struct Compiler::Routine {
	Vector<Parameter> parameters;
	SourceText body;
	Module* module = nullptr;
	bool is_global = false;
};

// The block passed to a mixin, to be placed where it uses '@content'.
struct Compiler::Content {
	const SourceText* body;
	Vector<Parameter> parameters;
	Scope* scope;
	Module* module;
	const Content* outer;
};

struct Compiler::Module {
	Scope scope;
	UnorderedMap<String, Routine> mixins;
	UnorderedMap<String, Routine> functions;
	UnorderedMap<String, Module*> named_modules;
	UnorderedMap<String, String> built_in_modules;
	Vector<Module*> open_modules; // Members are available without any name in front.
	Vector<Module*> forwarded_modules;
};

struct Compiler::Place {
	Sheet* sheet = nullptr;
	StringList selectors;
	String media;
	const Content* content = nullptr;
	String property_prefix;
	bool is_raw = false; // Inside of at-rules with their own kind of contents, such as '@keyframes'.
};

static bool IsNameCharacter(char character)
{
	return isalnum((unsigned char)character) || character == '-' || character == '_' || (unsigned char)character >= 0x80;
}

// Splits text such as '@include card(10px)' to its name 'card' and arguments '10px'. Returns false if there are no parentheses.
static bool SplitCall(const String& text, String& name, String& arguments)
{
	size_t end = 0;
	while (end < text.size() && (IsNameCharacter(text[end]) || text[end] == '.'))
		end++;
	name = text.substr(0, end);

	const size_t open = text.find('(', end);
	const size_t close = text.rfind(')');
	const bool has_arguments =
		(open != String::npos && close != String::npos && StringUtilities::StripWhitespace(text.substr(end, open - end)).empty());
	arguments = (has_arguments ? text.substr(open + 1, close - open - 1) : String());
	return has_arguments;
}

// Finds a separate word outside of any parentheses and strings.
static size_t FindWord(const String& text, const String& word)
{
	int depth = 0;
	char quote = '\0';
	for (size_t i = 0; i + word.size() <= text.size(); i++)
	{
		const char character = text[i];
		if (quote != '\0')
			quote = (character == quote ? '\0' : quote);
		else if (character == '"' || character == '\'')
			quote = character;
		else if (depth == 0 && text.compare(i, word.size(), word) == 0 && (i == 0 || !IsNameCharacter(text[i - 1])) &&
			(i + word.size() == text.size() || !IsNameCharacter(text[i + word.size()])))
			return i;
		depth += int(character == '(') - int(character == ')');
	}
	return String::npos;
}

static String RemoveQuotes(String text)
{
	text.erase(std::remove_if(text.begin(), text.end(), [](char c) { return c == '"' || c == '\''; }), text.end());
	return text;
}

// Sets the name of the at-rule, and its remaining header.
static bool SplitAtRule(const String& head, String& name, String& header)
{
	if (head.empty() || head[0] != '@')
		return false;
	size_t end = 1;
	while (end < head.size() && IsNameCharacter(head[end]))
		end++;
	name = head.substr(1, end - 1);
	header = StringUtilities::StripWhitespace(head.substr(end));
	return true;
}

Compiler::Compiler(LoadFile load_file) : load_file(std::move(load_file)) {}

Compiler::~Compiler() {}

template <typename... Args>
void Compiler::Warn(const char* format, const Args&... args) const
{
	const String message = CreateString(format, args...);
	Log::Message(Log::LT_WARNING, "%s:%d: %s", open_files.empty() ? "" : open_files.back().c_str(), current_line, message.c_str());
}

String Compiler::Compile(const String& source, const String& path, int first_line)
{
	Sheet sheet;
	Place place;
	place.sheet = &sheet;

	module = modules.emplace(path, MakeUnique<Module>()).first->second.get();
	open_files = {path};
	Run(SourceText{source, path, first_line}, place, module->scope);
	return sheet.Write(first_line);
}

void Compiler::Run(const SourceText& text, const Place& place, Scope& scope)
{
	Reader reader(text);
	bool is_condition_met = false;
	while (!has_returned)
	{
		const Statement statement = reader.ReadStatement();
		if (statement.end == '\0' && statement.head.empty())
			return;
		current_line = statement.line;
		if (depth == 0 && open_files.size() == 1)
			output_line = statement.line;
		if (statement.head.find('&') != String::npos)
		{
			const String selectors = JoinValues(place.selectors, ", ");
			parent_selector = (selectors.empty() ? Value() : Value::MakeWord(selectors));
		}

		String name, header;
		const bool is_at_rule = SplitAtRule(statement.head, name, header);
		if (statement.end == '{' && is_at_rule && (name == "if" || name == "else"))
		{
			const SourceText block = reader.ReadBlock();
			const bool is_else = (name == "else");
			if (is_else && StringUtilities::StartsWith(header, "if"))
				header = header.substr(2);
			const bool is_chosen = (!is_else || !is_condition_met) && (header.empty() || Evaluate(header, scope).IsTrue());
			is_condition_met = is_chosen || (is_else && is_condition_met);
			if (is_chosen)
				Run(block, place, scope);
		}
		else if (statement.end == '{')
			RunBlock(statement, reader, place, scope);
		else if (!statement.head.empty())
			RunLine(statement, place, scope);
	}
}

void Compiler::RunBlock(const Statement& statement, Reader& reader, const Place& place, Scope& scope)
{
	const SourceText block = reader.ReadBlock();
	String name, header;
	if (!SplitAtRule(statement.head, name, header))
	{
		// Tell nested properties 'font: { size: 10px }' apart from selectors such as 'a:hover { ... }'.
		const size_t colon = statement.head.find(':');
		const bool is_property = (colon != String::npos && colon > 0 && !place.selectors.empty() &&
			std::all_of(statement.head.begin(), statement.head.begin() + colon, IsNameCharacter) &&
			(colon + 1 == statement.head.size() || StringUtilities::IsWhitespace(statement.head[colon + 1])));
		if (is_property)
			RunNestedProperties(statement, block, place, scope);
		else
			RunRule(statement, block, place, scope);
		return;
	}

	if (name == "mixin" || name == "function")
		Define(name == "mixin" ? module->mixins : module->functions, header, block, scope);
	else if (name == "include")
		Include(header, &block, place, scope);
	else if (name == "for")
		RunFor(header, block, place, scope);
	else if (name == "each")
		RunEach(header, block, place, scope);
	else if (name == "while")
		RunWhile(header, block, place, scope);
	else if (name == "media")
	{
		Place inner = place;
		const String query = EvaluateQuery(header, scope);
		inner.media = (place.media.empty() ? query : place.media + " and " + query);
		Scope local{&scope, {}};
		Run(block, inner, local);
	}
	else if (name == "supports" || name == "layer")
	{
		Scope local{&scope, {}};
		Run(block, place, local);
	}
	else if (name == "at-root")
	{
		Place inner = place;
		if (header.empty())
		{
			inner.selectors.clear();
			Scope local{&scope, {}};
			Run(block, inner, local);
			return;
		}
		Statement rule = statement;
		rule.head = Interpolate(header, scope);
		if (rule.head.find('&') == String::npos)
			inner.selectors.clear();
		RunRule(rule, block, inner, scope);
	}
	else
	{
		// Rules with their own kind of contents, such as '@keyframes', '@font-face', '@spritesheet', and '@decorator'.
		Sheet contents;
		Place inner;
		inner.sheet = &contents;
		inner.content = place.content;
		inner.is_raw = true;
		Scope local{&scope, {}};
		const int line = output_line;
		Run(block, inner, local);
		place.sheet->AddBlock(place.media, "@" + name + " " + Interpolate(header, scope), contents, line);
	}
}

void Compiler::RunRule(const Statement& statement, const SourceText& block, const Place& place, Scope& scope)
{
	Place inner = place;
	inner.selectors.clear();
	inner.property_prefix.clear();

	const StringList selectors = SplitCommas(Interpolate(statement.head, scope));
	const StringList outer_selectors = (place.selectors.empty() ? StringList{""} : place.selectors);
	for (const String& outer : outer_selectors)
	{
		for (const String& selector : selectors)
		{
			if (selector.find('&') != String::npos)
				inner.selectors.push_back(StringUtilities::Replace(selector, "&", outer));
			else
				inner.selectors.push_back(outer.empty() ? selector : outer + " " + selector);
		}
	}

	Scope local{&scope, {}};
	Run(block, inner, local);
}

void Compiler::RunNestedProperties(const Statement& statement, const SourceText& block, const Place& place, Scope& scope)
{
	const size_t colon = statement.head.find(':');
	const String name = StringUtilities::StripWhitespace(statement.head.substr(0, colon));
	const String value = StringUtilities::StripWhitespace(statement.head.substr(colon + 1));
	if (!value.empty())
		Declare(name, value, place, scope);

	Place inner = place;
	inner.property_prefix = place.property_prefix + name + "-";
	Run(block, inner, scope);
}

void Compiler::RunLine(const Statement& statement, const Place& place, Scope& scope)
{
	String name, header;
	if (SplitAtRule(statement.head, name, header))
	{
		if (name == "include")
			Include(header, nullptr, place, scope);
		else if (name == "content")
			RunContent(header, place, scope);
		else if (name == "return")
		{
			returned_value = Evaluate(header, scope);
			has_returned = true;
		}
		else if (name == "extend")
		{
			const size_t optional = header.find('!');
			for (const String& target : SplitCommas(Interpolate(header.substr(0, optional), scope)))
				place.sheet->Extend(target, place.selectors);
		}
		else if (name == "import")
			Import(Interpolate(header, scope), place, scope);
		else if (name == "use" || name == "forward")
			Use(header, name == "forward", place, scope);
		else if (name == "warn" || name == "debug" || name == "error")
			Warn("%s", Evaluate(header, scope).ToPlain().c_str());
		else if (name != "charset")
			Warn("Unknown rule '@%s'.", name.c_str());
		return;
	}

	const size_t colon = statement.head.find(':');
	if (colon == String::npos)
	{
		Warn("Expected a declaration, found '%s'.", statement.head.c_str());
		return;
	}

	if (statement.head[0] == '$' || (statement.head.find(".$") < colon))
	{
		Assign(statement.head, scope);
		return;
	}

	// Look past any colon inside of an interpolated name, such as in '#{$a}: 1px'.
	size_t name_end = colon;
	for (size_t open = statement.head.find("#{"); open != String::npos && open < name_end; open = statement.head.find("#{", open + 1))
		name_end = Math::Max(name_end, statement.head.find(':', statement.head.find('}', open)));
	if (name_end == String::npos)
		name_end = colon;
	Declare(Interpolate(StringUtilities::StripWhitespace(statement.head.substr(0, name_end)), scope),
		StringUtilities::StripWhitespace(statement.head.substr(name_end + 1)), place, scope);
}

void Compiler::Declare(const String& name, const String& declared_value, const Place& place, Scope& scope)
{
	if (place.selectors.empty() && !place.is_raw)
	{
		Warn("The declaration '%s: %s' is not inside of any rule.", name.c_str(), declared_value.c_str());
		return;
	}

	String value = Interpolate(declared_value, scope);
	expression_scope = &scope;
	if (!Expression::IsPlainValue(value, *this))
	{
		const Value result = Evaluate(value, scope);
		if (result.Is(Value::Type::Null))
			return;
		value = result.ToCss();
	}
	place.sheet->AddDeclaration(place.media, place.selectors, place.property_prefix + name + ": " + value + ";", output_line);
}

void Compiler::Assign(const String& header, Scope& scope)
{
	const size_t colon = header.find(':');
	const size_t dollar = header.find('$');
	const String name = StringUtilities::StripWhitespace(header.substr(dollar + 1, colon - dollar - 1));
	String value = StringUtilities::StripWhitespace(header.substr(colon + 1));

	bool is_default = false;
	bool is_global = false;
	for (const char* flag : {"!default", "!global", "!default"})
	{
		if (StringUtilities::EndsWith(value, String(flag)))
		{
			(flag[1] == 'd' ? is_default : is_global) = true;
			value = StringUtilities::StripWhitespace(value.substr(0, value.size() - String(flag).size()));
		}
	}

	Scope* target = (is_global ? &scope.GetGlobal() : &scope);
	if (dollar > 0)
	{
		const auto it = module->named_modules.find(header.substr(0, dollar - 1));
		if (it == module->named_modules.end())
		{
			Warn("There is no module named '%s'.", header.substr(0, dollar - 1).c_str());
			return;
		}
		target = &it->second->scope;
	}

	const Value* existing = target->Find(name);
	if (is_default && existing && !existing->Is(Value::Type::Null))
		return;
	target->Assign(name, Evaluate(Interpolate(value, scope), scope));
}

void Compiler::RunFor(const String& header, const SourceText& block, const Place& place, Scope& scope)
{
	const size_t from = FindWord(header, "from");
	const size_t through = FindWord(header, "through");
	const size_t to = (through == String::npos ? FindWord(header, "to") : through);
	if (header.empty() || header[0] != '$' || from == String::npos || to == String::npos)
	{
		Warn("Expected '@for $i from 1 through 3', found '@for %s'.", header.c_str());
		return;
	}

	const String name = StringUtilities::StripWhitespace(header.substr(1, from - 1));
	const Value begin = Evaluate(header.substr(from + 4, to - from - 4), scope);
	const Value end = Evaluate(header.substr(to + (through == String::npos ? 2 : 7)), scope);
	const double step = (begin.number <= end.number ? 1.0 : -1.0);
	const double last = end.number + (through == String::npos ? 0.0 : step);
	for (double number = begin.number; (last - number) * step > 1e-9 && !has_returned; number += step)
	{
		Scope local{&scope, {}};
		local.variables[name] = Value::MakeNumber(number, begin.text);
		Run(block, place, local);
	}
}

void Compiler::RunEach(const String& header, const SourceText& block, const Place& place, Scope& scope)
{
	const size_t in = FindWord(header, "in");
	if (in == String::npos)
	{
		Warn("Expected '@each $item in $list', found '@each %s'.", header.c_str());
		return;
	}

	StringList names = SplitCommas(header.substr(0, in));
	for (String& name : names)
		name.erase(0, 1);
	for (const Value& element : Evaluate(header.substr(in + 2), scope).GetElements())
	{
		if (has_returned)
			return;
		Scope local{&scope, {}};
		const Vector<Value> values = (names.size() > 1 ? element.GetElements() : Vector<Value>{element});
		for (size_t i = 0; i < names.size(); i++)
			local.variables[names[i]] = (i < values.size() ? values[i] : Value());
		Run(block, place, local);
	}
}

void Compiler::RunWhile(const String& header, const SourceText& block, const Place& place, Scope& scope)
{
	for (int i = 0; !has_returned && Evaluate(header, scope).IsTrue(); i++)
	{
		if (i == MAX_ITERATIONS)
		{
			Warn("The loop '@while %s' does not end.", header.c_str());
			return;
		}
		Scope local{&scope, {}};
		Run(block, place, local);
	}
}

static StringList SplitParameter(const String& text)
{
	const size_t colon = text.find(':');
	String name = StringUtilities::StripWhitespace(text.substr(0, colon));
	if (!name.empty() && name[0] == '$')
		name.erase(0, 1);
	return {std::move(name), colon == String::npos ? String() : StringUtilities::StripWhitespace(text.substr(colon + 1))};
}

void Compiler::Define(UnorderedMap<String, Routine>& routines, const String& header, SourceText body, Scope& scope)
{
	Routine routine;
	String name, parameters;
	SplitCall(header, name, parameters);
	for (const String& text : SplitCommas(parameters))
	{
		const StringList parts = SplitParameter(text);
		Parameter parameter{parts[0], parts[1], StringUtilities::EndsWith(parts[0], "...")};
		if (parameter.takes_rest)
			parameter.name.resize(parameter.name.size() - 3);
		routine.parameters.push_back(std::move(parameter));
	}
	routine.body = std::move(body);
	routine.module = module;
	routine.is_global = !scope.outer;
	routines[name] = std::move(routine);
}

void Compiler::Bind(const Routine& routine, const Arguments& arguments, Scope& local)
{
	for (size_t i = 0; i < routine.parameters.size(); i++)
	{
		const Parameter& parameter = routine.parameters[i];
		Value value;
		if (parameter.takes_rest)
		{
			Vector<Value> rest;
			for (size_t j = i; j < arguments.values.size(); j++)
				rest.push_back(arguments.values[j]);
			value = Value::MakeList(std::move(rest), ',');
		}
		else if (const Value* argument = arguments.Get(i, parameter.name.c_str()))
			value = *argument;
		else if (!parameter.default_value.empty())
			value = Evaluate(parameter.default_value, local);
		else
			Warn("The argument '$%s' is missing.", parameter.name.c_str());
		local.variables[parameter.name] = std::move(value);
	}
}

void Compiler::Include(const String& header, const SourceText* block, const Place& place, Scope& scope)
{
	// The block can take arguments from the mixin, such as in '@include each-size using ($size)'.
	const size_t using_index = FindWord(header, "using");
	String name, arguments, unused_name, block_parameters;
	SplitCall(header.substr(0, using_index), name, arguments);
	if (using_index != String::npos)
		SplitCall(StringUtilities::StripWhitespace(header.substr(using_index + 5)), unused_name, block_parameters);

	const Routine* found = FindRoutine(name, &Module::mixins);
	if (!found || depth >= MAX_DEPTH)
	{
		Warn(found ? "The mixin '%s' never stops including itself." : "There is no mixin named '%s'.", name.c_str());
		return;
	}

	const Routine routine = *found;
	const Arguments given_arguments = EvaluateArguments(Interpolate(arguments, scope), scope);
	Content content{block, {}, &scope, module, place.content};
	for (const String& text : SplitCommas(block_parameters))
	{
		const StringList parts = SplitParameter(text);
		content.parameters.push_back({parts[0], parts[1], false});
	}

	Module* const previous_module = module;
	const int include_line = current_line;
	Scope local{routine.is_global ? &routine.module->scope : &scope, {}};
	module = routine.module;
	Bind(routine, given_arguments, local);

	Place inner = place;
	inner.content = (block ? &content : nullptr);
	depth++;
	Run(routine.body, inner, local);
	depth--;
	module = previous_module;
	current_line = include_line;
}

void Compiler::RunContent(const String& header, const Place& place, Scope& scope)
{
	const Content* content = place.content;
	if (!content || !content->body)
		return;

	String name, arguments;
	SplitCall(header, name, arguments);
	Routine block_routine;
	block_routine.parameters = content->parameters;
	Scope local{content->scope, {}};
	Bind(block_routine, EvaluateArguments(arguments, scope), local);

	Place inner = place;
	inner.content = content->outer;
	Module* const previous_module = module;
	module = content->module;
	Run(*content->body, inner, local);
	module = previous_module;
}

bool Compiler::FindFile(SourceText& file, const String& name) const
{
	String folder;
	if (name[0] != '/')
	{
		const String& current = open_files.back();
		folder = current.substr(0, current.rfind('/') + 1);
	}
	const String path = folder + name.substr(name[0] == '/' ? 1 : 0);
	const size_t file_index = path.rfind('/') + 1;
	const String partial_path = path.substr(0, file_index) + "_" + path.substr(file_index);
	for (const String& candidate : {path, partial_path, path + "/_index", path + "/index"})
	{
		for (const char* extension : {"", ".scss", ".rcss", ".css"})
		{
			file.path = StringUtilities::Replace(candidate + extension, "/./", "/");
			if (load_file(file.path, file.source))
				return true;
		}
	}
	return false;
}

void Compiler::Import(const String& names, const Place& place, Scope& scope)
{
	for (const String& declared_name : SplitCommas(names))
	{
		String name = RemoveQuotes(declared_name);
		if (StringUtilities::StartsWith(name, "url("))
			name = name.substr(4, name.size() - 5);

		SourceText file;
		if (name.empty() || !FindFile(file, name))
		{
			Warn("The style sheet '%s' was not found.", name.c_str());
			continue;
		}
		if (std::find(open_files.begin(), open_files.end(), file.path) != open_files.end())
			continue;
		const int import_line = current_line;
		open_files.push_back(file.path);
		Run(file, place, scope);
		open_files.pop_back();
		current_line = import_line;
	}
}

void Compiler::Use(const String& header, bool is_forward, const Place& place, Scope& scope)
{
	const size_t as = FindWord(header, "as");
	const size_t with = FindWord(header, "with");
	const String url = RemoveQuotes(StringUtilities::StripWhitespace(header.substr(0, Math::Min(as, with))));
	String name = (as == String::npos ? url.substr(url.find_last_of("/:") + 1)
									  : StringUtilities::StripWhitespace(header.substr(as + 2, with == String::npos ? String::npos : with - as - 2)));
	if (as == String::npos)
	{
		name = name.substr(name.find_first_not_of('_') == String::npos ? 0 : name.find_first_not_of('_'));
		name = name.substr(0, name.find('.'));
	}

	if (StringUtilities::StartsWith(url, "sass:"))
	{
		module->built_in_modules[name] = url.substr(5);
		return;
	}

	SourceText file;
	if (url.empty() || !FindFile(file, url))
	{
		Warn("The style sheet '%s' was not found.", url.c_str());
		return;
	}

	Module* used_module = nullptr;
	const auto it = modules.find(file.path);
	if (it != modules.end())
	{
		used_module = it->second.get();
	}
	else
	{
		used_module = modules.emplace(file.path, MakeUnique<Module>()).first->second.get();
		if (with != String::npos)
		{
			String unused_name, configuration;
			SplitCall(StringUtilities::StripWhitespace(header.substr(with + 4)), unused_name, configuration);
			for (auto& [variable, value] : EvaluateArguments(configuration, scope).named)
				used_module->scope.variables[variable] = value;
		}
		Module* const previous_module = module;
		const int use_line = current_line;
		open_files.push_back(file.path);
		module = used_module;
		Run(file, place, used_module->scope);
		module = previous_module;
		open_files.pop_back();
		current_line = use_line;
	}

	if (is_forward)
		module->forwarded_modules.push_back(used_module);
	else if (name == "*")
		module->open_modules.push_back(used_module);
	else
		module->named_modules[name] = used_module;
}

String Compiler::EvaluateQuery(const String& text, Scope& scope)
{
	// Only the values in '(name: value)' are expressions.
	const String query = Interpolate(text, scope);
	String result;
	size_t index = 0;
	for (size_t colon = query.find(':'); colon != String::npos; colon = query.find(':', index))
	{
		int parentheses = 1;
		size_t end = colon + 1;
		while (end < query.size() && (parentheses += int(query[end] == '(') - int(query[end] == ')')) > 0)
			end++;
		const String value = StringUtilities::StripWhitespace(query.substr(colon + 1, end - colon - 1));
		result += query.substr(index, colon - index) + ": " + (Expression::IsPlainValue(value, *this) ? value : Evaluate(value, scope).ToCss());
		index = end;
	}
	return result + query.substr(index);
}

String Compiler::Interpolate(const String& text, Scope& scope)
{
	String result;
	for (size_t index = 0; index < text.size();)
	{
		if (text.compare(index, 2, "#{") != 0)
		{
			result += text[index++];
			continue;
		}
		int braces = 1;
		size_t end = index + 2;
		for (; end < text.size() && braces > 0; end++)
			braces += int(text[end] == '{') - int(text[end] == '}');
		result += Evaluate(Interpolate(text.substr(index + 2, end - index - 3), scope), scope).ToPlain();
		index = end;
	}
	return result;
}

Value Compiler::Evaluate(const String& text, Scope& scope)
{
	Scope* const previous_scope = expression_scope;
	expression_scope = &scope;
	const String expression = StringUtilities::StripWhitespace(Interpolate(text, scope));
	Value result = Expression(expression, *this).Evaluate();
	expression_scope = previous_scope;
	return result;
}

Arguments Compiler::EvaluateArguments(const String& text, Scope& scope)
{
	Scope* const previous_scope = expression_scope;
	expression_scope = &scope;
	Arguments result = Expression(text, *this).EvaluateArguments();
	expression_scope = previous_scope;
	return result;
}

Compiler::Routine* Compiler::FindRoutine(const String& name, UnorderedMap<String, Routine> Module::* routines) const
{
	const Function<Routine*(Module&, const String&)> FindIn = [&](Module& owner, const String& routine_name) -> Routine* {
		const auto it = (owner.*routines).find(routine_name);
		if (it != (owner.*routines).end())
			return &it->second;
		for (Module* forwarded : owner.forwarded_modules)
		{
			if (Routine* routine = FindIn(*forwarded, routine_name))
				return routine;
		}
		return nullptr;
	};

	const size_t dot = name.find('.');
	if (dot != String::npos)
	{
		const auto it = module->named_modules.find(name.substr(0, dot));
		return it != module->named_modules.end() ? FindIn(*it->second, name.substr(dot + 1)) : nullptr;
	}
	if (Routine* routine = FindIn(*module, name))
		return routine;
	for (Module* open_module : module->open_modules)
	{
		if (Routine* routine = FindIn(*open_module, name))
			return routine;
	}
	return nullptr;
}

const Value* Compiler::FindVariable(const String& name)
{
	const Function<const Value*(const Module&, const String&)> FindIn = [&](const Module& owner, const String& variable_name) -> const Value* {
		if (const Value* value = owner.scope.Find(variable_name))
			return value;
		for (const Module* forwarded : owner.forwarded_modules)
		{
			if (const Value* value = FindIn(*forwarded, variable_name))
				return value;
		}
		return nullptr;
	};

	static const Value pi = Value::MakeNumber(3.141592653589793);
	static const Value e = Value::MakeNumber(2.718281828459045);

	const Value* value = nullptr;
	const size_t dot = name.find('.');
	if (name == "&")
		return &parent_selector;
	if (dot != String::npos)
	{
		const String module_name = name.substr(0, dot);
		const auto it = module->named_modules.find(module_name);
		if (it != module->named_modules.end())
			value = FindIn(*it->second, name.substr(dot + 1));
		else if (module->built_in_modules.count(module_name))
			value = (name.substr(dot + 1) == "pi" ? &pi : &e);
	}
	else
	{
		value = expression_scope->Find(name);
		for (size_t i = 0; !value && i < module->open_modules.size(); i++)
			value = FindIn(*module->open_modules[i], name);
	}
	if (!value)
		Warn("The variable '$%s' is not defined.", name.c_str());
	return value;
}

String Compiler::ResolveFunctionName(const String& name) const
{
	const size_t dot = name.find('.');
	if (dot == String::npos)
		return name;
	const auto it = module->built_in_modules.find(name.substr(0, dot));
	return it != module->built_in_modules.end() ? it->second + name.substr(dot) : name;
}

bool Compiler::HasFunction(const String& name)
{
	return FindRoutine(name, &Module::functions) || IsFunctionWithoutCssEquivalent(ResolveFunctionName(name));
}

bool Compiler::CallFunction(Value& result, const String& name, const Arguments& arguments)
{
	const Routine* found = FindRoutine(name, &Module::functions);
	if (!found)
	{
		const String resolved_name = ResolveFunctionName(name);
		const Value* argument = arguments.Get(0, "name");
		const String argument_name = (argument ? argument->ToPlain() : String());
		const auto Is = [&resolved_name](const char* function) { return resolved_name == function || resolved_name == String("meta.") + function; };
		if (Is("variable-exists"))
			result = Value::MakeBoolean(expression_scope->Find(argument_name) != nullptr);
		else if (Is("global-variable-exists"))
			result = Value::MakeBoolean(module->scope.Find(argument_name) != nullptr);
		else if (Is("mixin-exists"))
			result = Value::MakeBoolean(FindRoutine(argument_name, &Module::mixins) != nullptr);
		else if (Is("function-exists"))
			result = Value::MakeBoolean(HasFunction(argument_name));
		else if (Is("get-function"))
			result = Value::MakeWord(argument_name);
		else if (Is("call"))
		{
			const Value* function = arguments.Get(0, "function");
			Arguments remaining = arguments;
			if (!function || remaining.values.empty())
				return false;
			remaining.values.erase(remaining.values.begin());
			return CallFunction(result, function->ToPlain(), remaining);
		}
		else
			return resolved_name != name && CallBuiltInFunction(result, resolved_name, arguments);
		return true;
	}

	if (depth >= MAX_DEPTH)
	{
		Warn("The function '%s' never stops calling itself.", name.c_str());
		return true;
	}

	const Routine routine = *found;
	Module* const previous_module = module;
	Scope* const previous_scope = expression_scope;
	const int call_line = current_line;
	Scope local{routine.is_global ? &routine.module->scope : expression_scope, {}};
	module = routine.module;
	Bind(routine, arguments, local);

	Sheet unused_sheet;
	Place place;
	place.sheet = &unused_sheet;
	depth++;
	Run(routine.body, place, local);
	depth--;

	result = (has_returned ? std::move(returned_value) : Value());
	has_returned = false;
	returned_value = Value();
	module = previous_module;
	expression_scope = previous_scope;
	current_line = call_line;
	return true;
}

} // namespace Rml::Scss
