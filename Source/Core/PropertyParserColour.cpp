#include "PropertyParserColour.h"
#include "ControlledLifetimeResource.h"
#include <algorithm>
#include <cmath>
#include <string.h>
#include <utility>

namespace Rml {

// Helper function for hsl->rgb conversion.
static float HSL_f(float h, float s, float l, float n)
{
	float k = std::fmod((n + h * (1.0f / 30.0f)), 12.0f);
	float a = s * std::min(l, 1.0f - l);
	return l - a * std::max(-1.0f, std::min({k - 3.0f, 9.0f - k, 1.0f}));
}

// Reference: https://en.wikipedia.org/wiki/HSL_and_HSV#HSL_to_RGB_alternative
static void HSLAToRGBA(Array<float, 4>& vals)
{
	if (vals[1] == 0.0f)
	{
		vals[0] = vals[1] = vals[2];
	}
	else
	{
		float h = std::fmod(vals[0], 360.0f);
		if (h < 0)
			h += 360.0f;
		float s = vals[1];
		float l = vals[2];
		vals[0] = HSL_f(h, s, l, 0.0f);
		vals[1] = HSL_f(h, s, l, 8.0f);
		vals[2] = HSL_f(h, s, l, 4.0f);
	}
}

// Reference: https://en.wikipedia.org/wiki/SRGB#Definition
static float InverseSRGBNonlinearTransfer(float channel)
{
	return channel > 0.0031308f ? 1.055f * std::pow(channel, 1.0f / 2.4f) - 0.055f : 12.92f * channel;
}

// Reference: https://en.wikipedia.org/wiki/CIELAB_color_space#Converting_between_CIELAB_and_CIE_XYZ_coordinates
static void CIELABToRGBA(Array<float, 4>& values)
{
	float y_double_prime = (values[0] + 16.0f) / 116.0f;
	float x_double_prime = (values[1] / 500.0f) + y_double_prime;
	float z_double_prime = y_double_prime - (values[2] / 200.0f);

	float x_prime = (x_double_prime * x_double_prime * x_double_prime) > 0.008856f ? (x_double_prime * x_double_prime * x_double_prime)
																				   : (x_double_prime - (16.0f / 116.0f)) / 7.787f;
	float y_prime = (y_double_prime * y_double_prime * y_double_prime) > 0.008856f ? (y_double_prime * y_double_prime * y_double_prime)
																				   : (y_double_prime - (16.0f / 116.0f)) / 7.787f;
	float z_prime = (z_double_prime * z_double_prime * z_double_prime) > 0.008856f ? (z_double_prime * z_double_prime * z_double_prime)
																				   : (z_double_prime - (16.0f / 116.0f)) / 7.787f;

	static const Vector3f illuminant_d65_multiplicands(0.95047f, 1.0f, 1.08883f);

	float x = x_prime * illuminant_d65_multiplicands.x;
	float y = y_prime * illuminant_d65_multiplicands.y;
	float z = z_prime * illuminant_d65_multiplicands.z;

	static constexpr Array<Array<float, 3>, 3> xyz_to_srgb_matrix{
		Array<float, 3>{+3.2404548f, -1.5371389f, -0.4985315f},
		Array<float, 3>{-0.9692664f, +1.8760109f, +0.0415561f},
		Array<float, 3>{+0.0556434f, -0.2040259f, +1.0572252f},
	};

	float r = xyz_to_srgb_matrix[0][0] * x + xyz_to_srgb_matrix[0][1] * y + xyz_to_srgb_matrix[0][2] * z;
	float g = xyz_to_srgb_matrix[1][0] * x + xyz_to_srgb_matrix[1][1] * y + xyz_to_srgb_matrix[1][2] * z;
	float b = xyz_to_srgb_matrix[2][0] * x + xyz_to_srgb_matrix[2][1] * y + xyz_to_srgb_matrix[2][2] * z;

	values[0] = Math::Clamp(InverseSRGBNonlinearTransfer(r), 0.0f, 1.0f);
	values[1] = Math::Clamp(InverseSRGBNonlinearTransfer(g), 0.0f, 1.0f);
	values[2] = Math::Clamp(InverseSRGBNonlinearTransfer(b), 0.0f, 1.0f);
}

// References: https://en.wikipedia.org/wiki/Oklab_color_space#Conversions_between_color_spaces and https://bottosson.github.io/posts/oklab/
static void OklabToRGBA(Array<float, 4>& values)
{
	static constexpr Array<Array<float, 3>, 3> oklab_to_lms_prime_matrix{
		Array<float, 3>{+1.0f, +0.3963377774f, +0.2158037573f},
		Array<float, 3>{+1.0f, -0.1055613458f, -0.0638541728f},
		Array<float, 3>{+1.0f, -0.0894841775f, -1.2914855480f},
	};

	float lightness = values[0];
	float a_axis = values[1];
	float b_axis = values[2];

	float l_prime = oklab_to_lms_prime_matrix[0][0] * lightness + oklab_to_lms_prime_matrix[0][1] * a_axis + oklab_to_lms_prime_matrix[0][2] * b_axis;
	float m_prime = oklab_to_lms_prime_matrix[1][0] * lightness + oklab_to_lms_prime_matrix[1][1] * a_axis + oklab_to_lms_prime_matrix[1][2] * b_axis;
	float s_prime = oklab_to_lms_prime_matrix[2][0] * lightness + oklab_to_lms_prime_matrix[2][1] * a_axis + oklab_to_lms_prime_matrix[2][2] * b_axis;

	float l = l_prime * l_prime * l_prime;
	float m = m_prime * m_prime * m_prime;
	float s = s_prime * s_prime * s_prime;

	static constexpr Array<Array<float, 3>, 3> lms_to_srgb_matrix{
		Array<float, 3>{+4.0767416621f, -3.3077115913f, +0.2309699292f},
		Array<float, 3>{-1.2684380046f, +2.6097574011f, -0.3413193965f},
		Array<float, 3>{-0.0041960863f, -0.7034186147f, +1.7076147010f},
	};

	float r = lms_to_srgb_matrix[0][0] * l + lms_to_srgb_matrix[0][1] * m + lms_to_srgb_matrix[0][2] * s;
	float g = lms_to_srgb_matrix[1][0] * l + lms_to_srgb_matrix[1][1] * m + lms_to_srgb_matrix[1][2] * s;
	float b = lms_to_srgb_matrix[2][0] * l + lms_to_srgb_matrix[2][1] * m + lms_to_srgb_matrix[2][2] * s;

	values[0] = Math::Clamp(InverseSRGBNonlinearTransfer(r), 0.0f, 1.0f);
	values[1] = Math::Clamp(InverseSRGBNonlinearTransfer(g), 0.0f, 1.0f);
	values[2] = Math::Clamp(InverseSRGBNonlinearTransfer(b), 0.0f, 1.0f);
}

struct PropertyParserColourData {
	const UnorderedMap<String, Colourb> html_colours = {
		{"black", Colourb(0, 0, 0)},
		{"silver", Colourb(192, 192, 192)},
		{"gray", Colourb(128, 128, 128)},
		{"grey", Colourb(128, 128, 128)},
		{"white", Colourb(255, 255, 255)},
		{"maroon", Colourb(128, 0, 0)},
		{"red", Colourb(255, 0, 0)},
		{"orange", Colourb(255, 165, 0)},
		{"purple", Colourb(128, 0, 128)},
		{"fuchsia", Colourb(255, 0, 255)},
		{"green", Colourb(0, 128, 0)},
		{"lime", Colourb(0, 255, 0)},
		{"olive", Colourb(128, 128, 0)},
		{"yellow", Colourb(255, 255, 0)},
		{"navy", Colourb(0, 0, 128)},
		{"blue", Colourb(0, 0, 255)},
		{"teal", Colourb(0, 128, 128)},
		{"aqua", Colourb(0, 255, 255)},
		{"aliceblue", Colourb(240, 248, 255)},
		{"antiquewhite", Colourb(250, 235, 215)},
		{"aquamarine", Colourb(127, 255, 212)},
		{"azure", Colourb(240, 255, 255)},
		{"beige", Colourb(245, 245, 220)},
		{"bisque", Colourb(255, 228, 196)},
		{"blanchedalmond", Colourb(255, 235, 205)},
		{"blueviolet", Colourb(138, 43, 226)},
		{"brown", Colourb(165, 42, 42)},
		{"burlywood", Colourb(222, 184, 135)},
		{"cadetblue", Colourb(95, 158, 160)},
		{"chartreuse", Colourb(127, 255, 0)},
		{"chocolate", Colourb(210, 105, 30)},
		{"coral", Colourb(255, 127, 80)},
		{"cornflowerblue", Colourb(100, 149, 237)},
		{"cornsilk", Colourb(255, 248, 220)},
		{"crimson", Colourb(220, 20, 60)},
		{"cyan", Colourb(0, 255, 255)},
		{"darkblue", Colourb(0, 0, 139)},
		{"darkcyan", Colourb(0, 139, 139)},
		{"darkgoldenrod", Colourb(184, 134, 11)},
		{"darkgray", Colourb(169, 169, 169)},
		{"darkgreen", Colourb(0, 100, 0)},
		{"darkgrey", Colourb(169, 169, 169)},
		{"darkkhaki", Colourb(189, 183, 107)},
		{"darkmagenta", Colourb(139, 0, 139)},
		{"darkolivegreen", Colourb(85, 107, 47)},
		{"darkorange", Colourb(255, 140, 0)},
		{"darkorchid", Colourb(153, 50, 204)},
		{"darkred", Colourb(139, 0, 0)},
		{"darksalmon", Colourb(233, 150, 122)},
		{"darkseagreen", Colourb(143, 188, 143)},
		{"darkslateblue", Colourb(72, 61, 139)},
		{"darkslategray", Colourb(47, 79, 79)},
		{"darkslategrey", Colourb(47, 79, 79)},
		{"darkturquoise", Colourb(0, 206, 209)},
		{"darkviolet", Colourb(148, 0, 211)},
		{"deeppink", Colourb(255, 20, 147)},
		{"deepskyblue", Colourb(0, 191, 255)},
		{"dimgray", Colourb(105, 105, 105)},
		{"dimgrey", Colourb(105, 105, 105)},
		{"dodgerblue", Colourb(30, 144, 255)},
		{"firebrick", Colourb(178, 34, 34)},
		{"floralwhite", Colourb(255, 250, 240)},
		{"forestgreen", Colourb(34, 139, 34)},
		{"gainsboro", Colourb(220, 220, 220)},
		{"ghostwhite", Colourb(248, 248, 255)},
		{"gold", Colourb(255, 215, 0)},
		{"goldenrod", Colourb(218, 165, 32)},
		{"greenyellow", Colourb(173, 255, 47)},
		{"honeydew", Colourb(240, 255, 240)},
		{"hotpink", Colourb(255, 105, 180)},
		{"indianred", Colourb(205, 92, 92)},
		{"indigo", Colourb(75, 0, 130)},
		{"ivory", Colourb(255, 255, 240)},
		{"khaki", Colourb(240, 230, 140)},
		{"lavender", Colourb(230, 230, 250)},
		{"lavenderblush", Colourb(255, 240, 245)},
		{"lawngreen", Colourb(124, 252, 0)},
		{"lemonchiffon", Colourb(255, 250, 205)},
		{"lightblue", Colourb(173, 216, 230)},
		{"lightcoral", Colourb(240, 128, 128)},
		{"lightcyan", Colourb(224, 255, 255)},
		{"lightgoldenrodyellow", Colourb(250, 250, 210)},
		{"lightgray", Colourb(211, 211, 211)},
		{"lightgreen", Colourb(144, 238, 144)},
		{"lightgrey", Colourb(211, 211, 211)},
		{"lightpink", Colourb(255, 182, 193)},
		{"lightsalmon", Colourb(255, 160, 122)},
		{"lightseagreen", Colourb(32, 178, 170)},
		{"lightskyblue", Colourb(135, 206, 250)},
		{"lightslategray", Colourb(119, 136, 153)},
		{"lightslategrey", Colourb(119, 136, 153)},
		{"lightsteelblue", Colourb(176, 196, 222)},
		{"lightyellow", Colourb(255, 255, 224)},
		{"limegreen", Colourb(50, 205, 50)},
		{"linen", Colourb(250, 240, 230)},
		{"magenta", Colourb(255, 0, 255)},
		{"mediumaquamarine", Colourb(102, 205, 170)},
		{"mediumblue", Colourb(0, 0, 205)},
		{"mediumorchid", Colourb(186, 85, 211)},
		{"mediumpurple", Colourb(147, 112, 219)},
		{"mediumseagreen", Colourb(60, 179, 113)},
		{"mediumslateblue", Colourb(123, 104, 238)},
		{"mediumspringgreen", Colourb(0, 250, 154)},
		{"mediumturquoise", Colourb(72, 209, 204)},
		{"mediumvioletred", Colourb(199, 21, 133)},
		{"midnightblue", Colourb(25, 25, 112)},
		{"mintcream", Colourb(245, 255, 250)},
		{"mistyrose", Colourb(255, 228, 225)},
		{"moccasin", Colourb(255, 228, 181)},
		{"navajowhite", Colourb(255, 222, 173)},
		{"oldlace", Colourb(253, 245, 230)},
		{"olivedrab", Colourb(107, 142, 35)},
		{"orangered", Colourb(255, 69, 0)},
		{"orchid", Colourb(218, 112, 214)},
		{"palegoldenrod", Colourb(238, 232, 170)},
		{"palegreen", Colourb(152, 251, 152)},
		{"paleturquoise", Colourb(175, 238, 238)},
		{"palevioletred", Colourb(219, 112, 147)},
		{"papayawhip", Colourb(255, 239, 213)},
		{"peachpuff", Colourb(255, 218, 185)},
		{"peru", Colourb(205, 133, 63)},
		{"pink", Colourb(255, 192, 203)},
		{"plum", Colourb(221, 160, 221)},
		{"powderblue", Colourb(176, 224, 230)},
		{"rebeccapurple", Colourb(102, 51, 153)},
		{"rosybrown", Colourb(188, 143, 143)},
		{"royalblue", Colourb(65, 105, 225)},
		{"saddlebrown", Colourb(139, 69, 19)},
		{"salmon", Colourb(250, 128, 114)},
		{"sandybrown", Colourb(244, 164, 96)},
		{"seagreen", Colourb(46, 139, 87)},
		{"seashell", Colourb(255, 245, 238)},
		{"sienna", Colourb(160, 82, 45)},
		{"skyblue", Colourb(135, 206, 235)},
		{"slateblue", Colourb(106, 90, 205)},
		{"slategray", Colourb(112, 128, 144)},
		{"slategrey", Colourb(112, 128, 144)},
		{"snow", Colourb(255, 250, 250)},
		{"springgreen", Colourb(0, 255, 127)},
		{"steelblue", Colourb(70, 130, 180)},
		{"tan", Colourb(210, 180, 140)},
		{"thistle", Colourb(216, 191, 216)},
		{"tomato", Colourb(255, 99, 71)},
		{"turquoise", Colourb(64, 224, 208)},
		{"violet", Colourb(238, 130, 238)},
		{"wheat", Colourb(245, 222, 179)},
		{"whitesmoke", Colourb(245, 245, 245)},
		{"yellowgreen", Colourb(154, 205, 50)},
		{"transparent", Colourb(0, 0, 0, 0)},
	};
};

ControlledLifetimeResource<PropertyParserColourData> PropertyParserColour::parser_data;

void PropertyParserColour::Initialize()
{
	parser_data.Initialize();
}
void PropertyParserColour::Shutdown()
{
	parser_data.Shutdown();
}

PropertyParserColour::PropertyParserColour() {}

PropertyParserColour::~PropertyParserColour() {}

bool PropertyParserColour::ParseValue(Property& property, const String& value, const ParameterMap& /*parameters*/) const
{
	Colourb colour;
	if (!ParseColour(colour, value))
		return false;

	property.value = Variant(colour);
	property.unit = Unit::COLOUR;

	return true;
}

bool PropertyParserColour::ParseColour(Colourb& colour, const String& value)
{
	if (value.empty())
		return false;

	colour = {};

	if (value[0] == '#')
	{
		if (!ParseHexColour(colour, value))
			return false;
	}
	else if (value.substr(0, 3) == "rgb")
	{
		if (!ParseRGBColour(colour, value))
			return false;
	}
	else if (value.substr(0, 3) == "hsl")
	{
		if (!ParseHSLColour(colour, value))
			return false;
	}
	else if (value.substr(0, 3) == "lab" || value.substr(0, 3) == "lch")
	{
		if (!ParseCIELABColour(colour, value))
			return false;
	}
	else if (value.substr(0, 5) == "oklab" || value.substr(0, 5) == "oklch")
	{
		if (!ParseOklabColour(colour, value))
			return false;
	}
	else if (value.substr(0, 3) == "hwb")
	{
		if (!ParseHWBColour(colour, value))
			return false;
	}
	else if (value.substr(0, 10) == "color-mix(")
	{
		if (!ParseColourMix(colour, value))
			return false;
	}
	else
	{
		// Check for the specification of an HTML colour.
		auto it = parser_data->html_colours.find(StringUtilities::ToLower(value));
		if (it == parser_data->html_colours.end())
			return false;
		else
			colour = it->second;
	}

	return true;
}

bool PropertyParserColour::ParseHexColour(Colourb& colour, const String& value)
{
	char hex_values[4][2] = {{'f', 'f'}, {'f', 'f'}, {'f', 'f'}, {'f', 'f'}};

	switch (value.size())
	{
	// Single hex digit per channel, RGB and alpha.
	case 5:
		hex_values[3][0] = hex_values[3][1] = value[4];
		//-fallthrough
	// Single hex digit per channel, RGB only.
	case 4:
		hex_values[0][0] = hex_values[0][1] = value[1];
		hex_values[1][0] = hex_values[1][1] = value[2];
		hex_values[2][0] = hex_values[2][1] = value[3];
		break;

	// Two hex digits per channel, RGB and alpha.
	case 9:
		hex_values[3][0] = value[7];
		hex_values[3][1] = value[8];
		//-fallthrough
	// Two hex digits per channel, RGB only.
	case 7: memcpy(hex_values, &value.c_str()[1], sizeof(char) * 6); break;

	default: return false;
	}

	// Parse each of the colour elements.
	for (int i = 0; i < 4; i++)
	{
		int tens = Math::HexToDecimal(hex_values[i][0]);
		int ones = Math::HexToDecimal(hex_values[i][1]);
		if (tens == -1 || ones == -1)
			return false;

		colour[i] = (byte)(tens * 16 + ones);
	}

	return true;
}

// Splits the arguments of functions that can be written both as 'rgb(1, 2, 3, 0.5)' and 'rgb(1 2 3 / 50%)'. The result always has four values.
static bool GetColourArguments(StringList& arguments, const String& value)
{
	const size_t begin = value.find('(');
	const size_t end = value.rfind(')');
	if (begin == String::npos || end == String::npos || begin >= end)
		return false;

	String separated = value.substr(begin + 1, end - begin - 1);
	std::replace_if(separated.begin(), separated.end(), [](char c) { return c == ',' || c == '/' || StringUtilities::IsWhitespace(c); }, ' ');
	StringUtilities::ExpandString(arguments, separated, ' ', true);
	if (arguments.size() == 3)
		arguments.push_back("100%");
	return arguments.size() == 4;
}

static float ParseNumberOrPercentage(const String& value, float full_value)
{
	const float number = (float)atof(value.c_str());
	return StringUtilities::EndsWith(value, "%") ? number * full_value / 100.f : number;
}

// In addition to fractions as in CSS, we support alpha values up to 255.
static float ParseAlpha(const String& value)
{
	const float alpha = ParseNumberOrPercentage(value, 1.f);
	return Math::Clamp(alpha > 1.f ? alpha / 255.f : alpha, 0.f, 1.f);
}

static byte ToChannel(float value)
{
	return (byte)Math::Clamp(int(value * 255.f + 0.001f), 0, 255);
}

bool PropertyParserColour::ParseRGBColour(Colourb& colour, const String& value)
{
	StringList values;
	if (!GetColourArguments(values, value))
		return false;

	for (int i = 0; i < 3; ++i)
		colour[i] = (byte)Math::Clamp((int)ParseNumberOrPercentage(values[i], 255.f), 0, 255);
	colour[3] = ToChannel(ParseAlpha(values[3]));
	return true;
}

bool PropertyParserColour::ParseHSLColour(Colourb& colour, const String& value)
{
	StringList values;
	if (!GetColourArguments(values, value) || !StringUtilities::EndsWith(values[1], "%") || !StringUtilities::EndsWith(values[2], "%"))
		return false;

	Array<float, 4> channels = {(float)atof(values[0].c_str()), ParseNumberOrPercentage(values[1], 1.f), ParseNumberOrPercentage(values[2], 1.f),
		ParseAlpha(values[3])};
	HSLAToRGBA(channels);
	for (int i = 0; i < 4; ++i)
		colour[i] = ToChannel(channels[i]);
	return true;
}

bool PropertyParserColour::ParseHWBColour(Colourb& colour, const String& value)
{
	StringList values;
	if (!GetColourArguments(values, value))
		return false;

	float whiteness = ParseNumberOrPercentage(values[1], 1.f);
	float blackness = ParseNumberOrPercentage(values[2], 1.f);
	const float sum = Math::Max(whiteness + blackness, 1.f);
	whiteness /= sum;
	blackness /= sum;

	Array<float, 4> channels = {(float)atof(values[0].c_str()), 1.f, 0.5f, ParseAlpha(values[3])};
	HSLAToRGBA(channels);
	for (int i = 0; i < 3; ++i)
		colour[i] = ToChannel(channels[i] * (1.f - whiteness - blackness) + whiteness);
	colour[3] = ToChannel(channels[3]);
	return true;
}

bool PropertyParserColour::ParseColourMix(Colourb& colour, const String& value)
{
	// The color space is optional here, and colors are always mixed in sRGB.
	StringList arguments;
	const size_t begin = value.find('(');
	StringUtilities::ExpandString(arguments, value.substr(begin + 1, value.rfind(')') - begin - 1), ',', '(', ')');
	if (arguments.size() == 3 && StringUtilities::StartsWith(arguments[0], "in "))
		arguments.erase(arguments.begin());
	if (arguments.size() != 2)
		return false;

	Array<Colourb, 2> colours;
	Array<float, 2> weights = {-1.f, -1.f};
	for (size_t i = 0; i < 2; i++)
	{
		StringList words;
		StringUtilities::ExpandString(words, arguments[i], ' ', '(', ')', true);
		for (const String& word : words)
		{
			if (StringUtilities::EndsWith(word, "%"))
				weights[i] = ParseNumberOrPercentage(word, 1.f);
			else if (!ParseColour(colours[i], word))
				return false;
		}
	}
	if (weights[0] < 0.f)
		weights[0] = (weights[1] < 0.f ? 0.5f : 1.f - weights[1]);
	if (weights[1] < 0.f)
		weights[1] = 1.f - weights[0];
	const float sum = weights[0] + weights[1];
	if (sum <= 0.f)
		return false;

	const float alpha_0 = float(colours[0].alpha) * weights[0] / sum;
	const float alpha_1 = float(colours[1].alpha) * weights[1] / sum;
	const float alpha = alpha_0 + alpha_1;
	for (int i = 0; i < 3 && alpha > 0.f; i++)
		colour[i] = (byte)Math::RoundToInteger((float(colours[0][i]) * alpha_0 + float(colours[1][i]) * alpha_1) / alpha);
	colour[3] = (byte)Math::RoundToInteger(alpha * Math::Min(sum, 1.f));
	return true;
}

bool PropertyParserColour::ParseCIELABColour(Colourb& colour, const String& value)
{
	StringList values;
	values.reserve(5);
	if (!GetColourFunctionValues(values, value, false))
		return false;

	// Check if we have an alpha component.
	if (values.size() == 5)
	{
		if (values[3] != "/")
			return false;

		values[3] = std::move(values[4]);
		values.pop_back();
	}
	else
	{
		if (values.size() != 3)
			return false;

		values.push_back("1.0");
	}

	Array<float, 4> lab_values;

	// Parse lightness and alpha (same for both lab and lch).
	for (int i : {0, 3})
	{
		// Value can either be 'none' (representing 0.0), a percentage between 0% and 100%, or a number (between 0.0 and 100.0 for lightness and between 0.0 and 1.0 for alpha).
		if (values[i] == "none")
			lab_values[i] = 0.0f;
		else if (values[i][values[i].size() - 1] == '%')
		{
			lab_values[i] = (float)atof(values[i].substr(0, values[i].size() - 1).c_str());
			if (i == 3)
				lab_values[i] /= 100.0f;
		}
		else
			lab_values[i] = (float)atof(values[i].c_str());

		lab_values[i] = Math::Clamp(lab_values[i], 0.0f, i == 0 ? 100.0f : 1.0f);
	}

	// Determine if colour is in CIELAB or CIELCh space.
	if (value.substr(0, 3) == "lab")
	{
		// Parse A-axis (green-to-red) and B-axis (blue-to-yellow).
		for (int i : {1, 2})
		{
			// Value can either be 'none' (representing 0.0), a percentage between -100% and +100% (representing -125.0 to +125.0), or a number.
			if (values[i] == "none")
				lab_values[i] = 0.0f;
			else if (values[i][values[i].size() - 1] == '%')
			{
				static constexpr float cielab_axis_percentage_bound = 125.0f;
				lab_values[i] = (float)atof(values[i].substr(0, values[i].size() - 1).c_str()) / 100.0f * cielab_axis_percentage_bound;
			}
			else
				lab_values[i] = (float)atof(values[i].c_str());

			// Whilst the axis values are theoretically unbounded, in practice, they only exist between -160.0 and +160.0.
			static constexpr float cielab_axis_bound_limit = 160.0f;
			lab_values[i] = Math::Clamp(lab_values[i], -cielab_axis_bound_limit, +cielab_axis_bound_limit);
		}
	}
	else
	{
		// Parse chroma; value can either be 'none' (representing 0.0), a percentage between 0% and 100% (representing 0.0 to 150.0), or a number.
		float chroma = 0.0f;
		if (values[1] == "none")
			chroma = 0.0f;
		else if (values[1][values[1].size() - 1] == '%')
		{
			static constexpr float cielch_maximum_percentage_chroma = 150.0f;
			chroma = (float)atof(values[1].substr(0, values[1].size() - 1).c_str()) / 100.0f * cielch_maximum_percentage_chroma;
		}
		else
			chroma = (float)atof(values[1].c_str());

		// Whilst the chroma is theoretically unbounded, in practice, it does not exceed 230.0.
		static constexpr float cielch_maximum_chroma = 230.0f;
		chroma = Math::Clamp(chroma, 0.0f, cielch_maximum_chroma);

		// Parse hue; value can either be 'none' (representing 0.0), or an angle.
		float hue = 0.0f;
		if (values[2] == "none")
			hue = 0.0f;
		else
			hue = (float)atof(values[2].c_str());

		// Convert LCh polar coordinates to LAB Cartesian coordinates.
		lab_values[1] = chroma * Math::Cos(Math::DegreesToRadians(hue));
		lab_values[2] = chroma * Math::Sin(Math::DegreesToRadians(hue));
	}

	CIELABToRGBA(lab_values);
	for (int i = 0; i < 4; ++i)
		colour[i] = (byte)(Math::Clamp((int)(lab_values[i] * 255.0f), 0, 255));

	return true;
}

bool PropertyParserColour::ParseOklabColour(Colourb& colour, const String& value)
{
	StringList values;
	values.reserve(5);
	if (!GetColourFunctionValues(values, value, false))
		return false;

	// Check if we have an alpha component.
	if (values.size() == 5)
	{
		if (values[3] != "/")
			return false;

		values[3] = std::move(values[4]);
		values.pop_back();
	}
	else
	{
		if (values.size() != 3)
			return false;

		values.push_back("1.0");
	}

	Array<float, 4> oklab_values;

	// Parse lightness and alpha (same for both Oklab and Oklch).
	for (int i : {0, 3})
	{
		// Value can either be 'none' (representing 0.0), a percentage between 0% and 100%, or a number between 0.0 and 1.0.
		if (values[i] == "none")
			oklab_values[i] = 0.0f;
		else if (values[i][values[i].size() - 1] == '%')
			oklab_values[i] = (float)atof(values[i].substr(0, values[i].size() - 1).c_str()) / 100.0f;
		else
			oklab_values[i] = (float)atof(values[i].c_str());

		oklab_values[i] = Math::Clamp(oklab_values[i], 0.0f, 1.0f);
	}

	// Determine if colour is in Oklab or Oklch space.
	if (value.substr(0, 5) == "oklab")
	{
		// Parse A-axis (green-to-red) and B-axis (blue-to-yellow).
		for (int i : {1, 2})
		{
			// Value can either be 'none' (representing 0.0), a percentage between -100% and +100% (representing -0.4 to +0.4), or a number.
			if (values[i] == "none")
				oklab_values[i] = 0.0f;
			else if (values[i][values[i].size() - 1] == '%')
			{
				static constexpr float oklab_axis_percentage_bound = 0.4f;
				oklab_values[i] = (float)atof(values[i].substr(0, values[i].size() - 1).c_str()) / 100.0f * oklab_axis_percentage_bound;
			}
			else
				oklab_values[i] = (float)atof(values[i].c_str());

			// Whilst the axis values are theoretically unbounded, in practice, they only exist between -0.5 and +0.5.
			static constexpr float oklab_axis_bound_limit = 0.5f;
			oklab_values[i] = Math::Clamp(oklab_values[i], -oklab_axis_bound_limit, +oklab_axis_bound_limit);
		}
	}
	else
	{
		// Parse chroma; value can either be 'none' (representing 0.0), a percentage between 0% and 100% (representing 0.0 to 0.4), or a number.
		float chroma = 0.0f;
		if (values[1] == "none")
			chroma = 0.0f;
		else if (values[1][values[1].size() - 1] == '%')
		{
			static constexpr float oklch_maximum_percentage_chroma = 0.4f;
			chroma = (float)atof(values[1].substr(0, values[1].size() - 1).c_str()) / 100.0f * oklch_maximum_percentage_chroma;
		}
		else
			chroma = (float)atof(values[1].c_str());

		// Whilst the chroma is theoretically unbounded, in practice, it does not exceed 0.5.
		static constexpr float oklch_maximum_chroma = 0.5f;
		chroma = Math::Clamp(chroma, 0.0f, oklch_maximum_chroma);

		// Parse hue; value can either be 'none' (representing 0.0), or an angle.
		float hue = 0.0f;
		if (values[2] == "none")
			hue = 0.0f;
		else
			hue = (float)atof(values[2].c_str());

		// Convert Oklch polar coordinates to Oklab Cartesian coordinates.
		oklab_values[1] = chroma * Math::Cos(Math::DegreesToRadians(hue));
		oklab_values[2] = chroma * Math::Sin(Math::DegreesToRadians(hue));
	}

	OklabToRGBA(oklab_values);
	for (int i = 0; i < 4; ++i)
		colour[i] = (byte)(Math::Clamp((int)(oklab_values[i] * 255.0f), 0, 255));

	return true;
}

bool PropertyParserColour::GetColourFunctionValues(StringList& values, const String& value, bool is_comma_separated)
{
	size_t find = value.find('(');
	if (find == String::npos)
		return false;

	size_t begin_values = find + 1;

	StringUtilities::ExpandString(values, value.substr(begin_values, value.rfind(')') - begin_values), is_comma_separated ? ',' : ' ',
		!is_comma_separated);

	return true;
}

} // namespace Rml
