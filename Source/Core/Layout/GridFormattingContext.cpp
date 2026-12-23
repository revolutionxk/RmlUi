#include "GridFormattingContext.h"
#include "../../../Include/RmlUi/Core/ComputedValues.h"
#include "../../../Include/RmlUi/Core/Element.h"
#include "../../../Include/RmlUi/Core/ElementScroll.h"
#include "../../../Include/RmlUi/Core/Profiling.h"
#include "../Calculation.h"
#include "../ElementStyle.h"
#include "ContainerBox.h"
#include "GridTemplate.h"
#include "LayoutDetails.h"
#include <algorithm>
#include <float.h>
#include <numeric>

namespace Rml {

using Style::AlignSelf;

struct GridSpan {
	int begin = -1; // Negative means that the item is automatically placed.
	int size = 1;

	bool IsPlaced() const { return begin >= 0; }
	int GetEnd() const { return begin + size; }
};

struct GridItem {
	Element* element = nullptr;
	Box box;
	Array<GridSpan, 2> spans;
	Array<AlignSelf, 2> alignment;
	float content_height = 0.f;
};

/**
    One axis of the grid. In the following, axis 0 means columns, and axis 1 means rows.
 */
struct GridAxis {
	GridTrackList list;
	Vector<GridTrack> implicit_tracks;
	int num_explicit = 0;

	float available = -1.f; // Negative means indefinite.
	float gap = 0.f;

	Vector<float> sizes;
	Vector<float> offsets;

	float GetTotalGap() const { return gap * Math::Max((float)sizes.size() - 1.f, 0.f); }
	float GetTotalSize() const { return std::accumulate(sizes.begin(), sizes.end(), GetTotalGap()); }
	float GetSpanSize(const GridSpan& span) const
	{
		return std::accumulate(sizes.begin() + span.begin, sizes.begin() + span.GetEnd(), gap * float(span.size - 1));
	}
};

using GetContribution = Function<float(const GridItem& item, bool minimum)>;

static bool IsDefinite(const GridTrackSize& size, float available)
{
	if (size.type != GridTrackSize::Type::Length)
		return false;
	const bool relative = (size.length.unit == Unit::PERCENT ||
		(size.length.unit == Unit::CALCULATION && size.length.value.GetReference<String>().find('%') != String::npos));
	return !relative || available >= 0.f;
}

static float ResolveTrackSize(const GridTrackSize& size, Element* element, float available)
{
	return Math::Max(ResolveLengthPercentage(size.length, element, available), 0.f);
}

static int CountAutoRepetitions(const GridAxis& axis, Element* element)
{
	if (axis.available < 0.f)
		return 1;

	const auto Sum = [&](const Vector<GridTrack>& tracks) {
		float sum = axis.gap * (float)tracks.size();
		for (const GridTrack& track : tracks)
		{
			if (IsDefinite(track.max, axis.available))
				sum += ResolveTrackSize(track.max, element, axis.available);
			else if (IsDefinite(track.min, axis.available))
				sum += ResolveTrackSize(track.min, element, axis.available);
		}
		return sum;
	};
	const float repeated_size = Math::Max(Sum(axis.list.repeated_tracks), 1.f);
	return Math::Max(Math::RoundDownToInteger((axis.available + axis.gap - Sum(axis.list.tracks) + 0.01f) / repeated_size), 1);
}

static void BuildExplicitTracks(GridAxis& axis, Element* element, PropertyId template_id, PropertyId auto_id, int num_area_tracks)
{
	const ElementStyle* style = element->GetStyle();
	ParseGridTrackList(axis.list, style->GetLocalString(template_id));
	axis.list.ExpandAutoRepeat(CountAutoRepetitions(axis, element));

	GridTrackList implicit_list;
	ParseGridTrackList(implicit_list, style->GetLocalString(auto_id));
	axis.implicit_tracks = std::move(implicit_list.tracks);
	if (axis.implicit_tracks.empty())
		axis.implicit_tracks.emplace_back();

	axis.num_explicit = Math::Max((int)axis.list.tracks.size(), num_area_tracks);
	axis.list.line_names.resize(axis.num_explicit + 1);
}

static void AddImplicitTracks(GridAxis& axis, int num_tracks)
{
	const int num_template_tracks = (int)axis.list.tracks.size();
	for (int i = num_template_tracks; i < num_tracks; i++)
		axis.list.tracks.push_back(axis.implicit_tracks[(i - num_template_tracks) % axis.implicit_tracks.size()]);
}

static int FindNamedLine(const GridAxis& axis, const String& name, int number)
{
	const int num_lines = (int)axis.list.line_names.size();
	const int step = (number < 0 ? -1 : 1);
	int remaining = Math::Max(Math::Absolute(number), 1);
	for (int i = (step > 0 ? 0 : num_lines - 1); i >= 0 && i < num_lines; i += step)
	{
		const StringList& names = axis.list.line_names[i];
		if (std::find(names.begin(), names.end(), name) != names.end() && --remaining == 0)
			return i;
	}
	return -1;
}

static int FindLine(const GridAxis& axis, const GridLine& line, bool is_end)
{
	if (line.name.empty())
		return line.number > 0 ? line.number - 1 : Math::Max(axis.num_explicit + 1 + line.number, 0);

	int index = -1;
	if (line.number == 0)
		index = FindNamedLine(axis, line.name + (is_end ? "-end" : "-start"), 1);
	if (index < 0)
		index = FindNamedLine(axis, line.name, line.number);
	return index >= 0 ? index : axis.num_explicit + 1;
}

static GridSpan ResolveSpan(const GridAxis& axis, const GridLine& start, const GridLine& end)
{
	const auto FindSpannedLine = [&axis](int from, const GridLine& line, int direction) {
		if (line.name.empty())
			return from + direction * line.number;
		int remaining = Math::Max(line.number, 1);
		for (int i = from + direction; i >= 0 && i < (int)axis.list.line_names.size(); i += direction)
		{
			const StringList& names = axis.list.line_names[i];
			if (std::find(names.begin(), names.end(), line.name) != names.end() && --remaining == 0)
				return i;
		}
		return from + direction;
	};

	if (!start.IsDefinite() && !end.IsDefinite())
	{
		const GridLine& span = (start.is_span ? start : end);
		return {-1, span.is_span && span.name.empty() ? span.number : 1};
	}

	int begin_line = 0;
	int end_line = 0;
	if (start.IsDefinite())
	{
		begin_line = FindLine(axis, start, false);
		end_line = (end.IsDefinite() ? FindLine(axis, end, true) : end.is_span ? FindSpannedLine(begin_line, end, 1) : begin_line + 1);
	}
	else
	{
		end_line = FindLine(axis, end, true);
		begin_line = (start.is_span ? FindSpannedLine(end_line, start, -1) : end_line - 1);
	}
	if (begin_line > end_line)
		std::swap(begin_line, end_line);
	begin_line = Math::Max(begin_line, 0);
	return {begin_line, Math::Max(end_line - begin_line, 1)};
}

/**
    Finds free cells for the items without a definite position. The major axis is the one that grows as items are added to the grid.
 */
class GridPlacement {
public:
	GridPlacement(Vector<GridItem>& items, int major, bool dense, int num_minor) : items(items), major(major), minor(1 - major), dense(dense)
	{
		num_minor_tracks = num_minor;
		for (const GridItem& item : items)
			num_minor_tracks = Math::Max(num_minor_tracks, Math::Max(item.spans[minor].begin, 0) + item.spans[minor].size);
	}

	void Place()
	{
		for (GridItem& item : items)
		{
			if (item.spans[major].IsPlaced() && item.spans[minor].IsPlaced())
				Occupy(item);
		}

		UnorderedMap<int, int> line_cursors;
		for (GridItem& item : items)
		{
			if (!item.spans[major].IsPlaced() || item.spans[minor].IsPlaced())
				continue;
			int& cursor = line_cursors[item.spans[major].begin];
			int position = (dense ? 0 : cursor);
			while (!IsFree(item.spans[major].begin, position, item))
				position++;
			item.spans[minor].begin = position;
			cursor = item.spans[minor].GetEnd();
			num_minor_tracks = Math::Max(num_minor_tracks, cursor);
			Occupy(item);
		}

		int major_cursor = 0;
		int minor_cursor = 0;
		for (GridItem& item : items)
		{
			if (item.spans[major].IsPlaced())
				continue;
			if (dense)
				major_cursor = minor_cursor = 0;

			if (item.spans[minor].IsPlaced())
			{
				if (item.spans[minor].begin < minor_cursor)
					major_cursor++;
				minor_cursor = item.spans[minor].begin;
				while (!IsFree(major_cursor, minor_cursor, item))
					major_cursor++;
			}
			else
			{
				while (minor_cursor + item.spans[minor].size > num_minor_tracks || !IsFree(major_cursor, minor_cursor, item))
				{
					minor_cursor++;
					if (minor_cursor + item.spans[minor].size > num_minor_tracks)
					{
						minor_cursor = 0;
						major_cursor++;
					}
				}
			}
			item.spans[major].begin = major_cursor;
			item.spans[minor].begin = minor_cursor;
			Occupy(item);
		}
	}

private:
	bool IsFree(int major_begin, int minor_begin, const GridItem& item) const
	{
		for (int i = major_begin; i < major_begin + item.spans[major].size && i < (int)occupied.size(); i++)
		{
			for (int j = minor_begin; j < minor_begin + item.spans[minor].size && j < (int)occupied[i].size(); j++)
			{
				if (occupied[i][j])
					return false;
			}
		}
		return true;
	}

	void Occupy(const GridItem& item)
	{
		occupied.resize(Math::Max(occupied.size(), (size_t)item.spans[major].GetEnd()));
		for (int i = item.spans[major].begin; i < item.spans[major].GetEnd(); i++)
		{
			occupied[i].resize(Math::Max(occupied[i].size(), (size_t)item.spans[minor].GetEnd()));
			std::fill(occupied[i].begin() + item.spans[minor].begin, occupied[i].begin() + item.spans[minor].GetEnd(), true);
		}
	}

	Vector<GridItem>& items;
	const int major;
	const int minor;
	const bool dense;
	int num_minor_tracks = 0;
	Vector<Vector<bool>> occupied;
};

static void CollapseEmptyTracks(GridAxis& axis, Vector<GridItem>& items, int axis_index)
{
	for (int i = (int)axis.list.tracks.size() - 1; i >= 0; i--)
	{
		const bool is_used = std::any_of(items.begin(), items.end(),
			[&](const GridItem& item) { return item.spans[axis_index].begin <= i && i < item.spans[axis_index].GetEnd(); });
		if (!axis.list.tracks[i].collapses || is_used)
			continue;
		axis.list.tracks.erase(axis.list.tracks.begin() + i);
		for (GridItem& item : items)
			item.spans[axis_index].begin -= int(item.spans[axis_index].begin > i);
	}
}

static void GrowFractionalTracks(GridAxis& axis, const Vector<GridItem>& items, int axis_index, const GetContribution& contribution)
{
	const Vector<GridTrack>& tracks = axis.list.tracks;
	Vector<bool> flexible(tracks.size());
	for (size_t i = 0; i < tracks.size(); i++)
		flexible[i] = (tracks[i].max.type == GridTrackSize::Type::Fraction);
	if (std::none_of(flexible.begin(), flexible.end(), [](bool value) { return value; }))
		return;

	// Finds the size of a single fraction such that the tracks fill the given space.
	const auto FindFraction = [&](size_t begin, size_t end, float space, Vector<bool> candidates) {
		for (;;)
		{
			float leftover = space - axis.gap * float(end - begin - 1);
			float sum = 0.f;
			for (size_t i = begin; i < end; i++)
			{
				if (candidates[i])
					sum += tracks[i].max.fraction;
				else
					leftover -= axis.sizes[i];
			}
			const float fraction = Math::Max(leftover, 0.f) / Math::Max(sum, 1.f);
			bool restart = false;
			for (size_t i = begin; i < end; i++)
			{
				if (candidates[i] && axis.sizes[i] > fraction * tracks[i].max.fraction)
				{
					candidates[i] = false;
					restart = true;
				}
			}
			if (!restart)
				return fraction;
		}
	};

	float fraction = 0.f;
	if (axis.available >= 0.f)
	{
		fraction = FindFraction(0, tracks.size(), axis.available, flexible);
	}
	else
	{
		for (size_t i = 0; i < tracks.size(); i++)
		{
			if (flexible[i])
				fraction = Math::Max(fraction, axis.sizes[i] / Math::Max(tracks[i].max.fraction, 1.f));
		}
		for (const GridItem& item : items)
		{
			const GridSpan& span = item.spans[axis_index];
			if (std::any_of(flexible.begin() + span.begin, flexible.begin() + span.GetEnd(), [](bool value) { return value; }))
				fraction = Math::Max(fraction, FindFraction(span.begin, span.GetEnd(), contribution(item, false), flexible));
		}
	}

	for (size_t i = 0; i < tracks.size(); i++)
	{
		if (flexible[i])
			axis.sizes[i] = Math::Max(axis.sizes[i], fraction * tracks[i].max.fraction);
	}
}

// Based on the CSS track sizing algorithm, see https://www.w3.org/TR/css-grid-1/#algo-track-sizing
static void SizeTracks(GridAxis& axis, Element* element, const Vector<GridItem>& items, int axis_index, bool stretch,
	const GetContribution& contribution)
{
	const Vector<GridTrack>& tracks = axis.list.tracks;
	const size_t num_tracks = tracks.size();
	axis.sizes.assign(num_tracks, 0.f);
	Vector<float> limits(num_tracks, FLT_MAX);

	const auto IsFlexible = [&](size_t i) { return tracks[i].max.type == GridTrackSize::Type::Fraction; };
	const auto HasIntrinsicMin = [&](size_t i) { return !IsDefinite(tracks[i].min, axis.available); };
	const auto HasIntrinsicMax = [&](size_t i) { return !IsFlexible(i) && (tracks[i].fit_content || !IsDefinite(tracks[i].max, axis.available)); };

	for (size_t i = 0; i < num_tracks; i++)
	{
		if (!HasIntrinsicMin(i))
			axis.sizes[i] = ResolveTrackSize(tracks[i].min, element, axis.available);
		if (!HasIntrinsicMax(i) && !IsFlexible(i))
			limits[i] = Math::Max(ResolveTrackSize(tracks[i].max, element, axis.available), axis.sizes[i]);
	}

	// Grow the tracks to fit their items, starting with the ones that span the fewest tracks.
	struct SpanningItem {
		const GridItem* item;
		bool crosses_flexible;
		int span;
	};
	Vector<SpanningItem> spanning_items;
	for (const GridItem& item : items)
	{
		const GridSpan& span = item.spans[axis_index];
		bool is_intrinsic = false;
		bool crosses_flexible = false;
		for (int i = span.begin; i < span.GetEnd(); i++)
		{
			is_intrinsic |= (HasIntrinsicMin(i) || HasIntrinsicMax(i));
			crosses_flexible |= IsFlexible(i);
		}
		if (is_intrinsic)
			spanning_items.push_back({&item, crosses_flexible, span.size});
	}
	std::stable_sort(spanning_items.begin(), spanning_items.end(),
		[](const SpanningItem& a, const SpanningItem& b) { return a.crosses_flexible != b.crosses_flexible ? b.crosses_flexible : a.span < b.span; });

	for (const SpanningItem& spanning_item : spanning_items)
	{
		const GridSpan& span = spanning_item.item->spans[axis_index];
		const auto Distribute = [&](Vector<float>& targets, float wanted, const auto& Accepts) {
			float extra = wanted - axis.gap * float(span.size - 1);
			float sum_weights = 0.f;
			const auto GetWeight = [&](int i) { return IsFlexible(i) ? Math::Max(tracks[i].max.fraction, 0.001f) : 1.f; };
			for (int i = span.begin; i < span.GetEnd(); i++)
			{
				extra -= (targets[i] == FLT_MAX ? axis.sizes[i] : targets[i]);
				sum_weights += (Accepts(i) ? GetWeight(i) : 0.f);
			}
			if (sum_weights == 0.f)
				return;
			for (int i = span.begin; i < span.GetEnd(); i++)
			{
				if (Accepts(i))
					targets[i] = (targets[i] == FLT_MAX ? axis.sizes[i] : targets[i]) + Math::Max(extra, 0.f) * GetWeight(i) / sum_weights;
			}
		};

		const auto AcceptsMin = [&](int i) { return HasIntrinsicMin(i) && IsFlexible(i) == spanning_item.crosses_flexible; };
		const auto AcceptsMaxContent = [&](int i) { return AcceptsMin(i) && tracks[i].min.type == GridTrackSize::Type::MaxContent; };
		const auto AcceptsMax = [&](int i) { return HasIntrinsicMax(i) && tracks[i].max.type != GridTrackSize::Type::MinContent; };

		bool has_min = false;
		bool has_max_content = false;
		bool has_max = false;
		for (int i = span.begin; i < span.GetEnd(); i++)
		{
			has_min |= AcceptsMin(i);
			has_max_content |= AcceptsMaxContent(i);
			has_max |= (AcceptsMax(i) && !spanning_item.crosses_flexible);
		}
		if (has_min)
			Distribute(axis.sizes, contribution(*spanning_item.item, true), AcceptsMin);
		if (has_max_content)
			Distribute(axis.sizes, contribution(*spanning_item.item, false), AcceptsMaxContent);
		if (has_max)
			Distribute(limits, contribution(*spanning_item.item, false), AcceptsMax);
	}

	for (size_t i = 0; i < num_tracks; i++)
	{
		if (IsFlexible(i))
			continue;
		if (limits[i] == FLT_MAX)
			limits[i] = axis.sizes[i];
		if (tracks[i].fit_content && IsDefinite(tracks[i].max, axis.available))
			limits[i] = Math::Min(limits[i], ResolveTrackSize(tracks[i].max, element, axis.available));
		limits[i] = Math::Max(limits[i], axis.sizes[i]);
	}

	// Let the tracks grow towards their limits as long as there is free space.
	if (axis.available < 0.f)
	{
		for (size_t i = 0; i < num_tracks; i++)
			axis.sizes[i] = (IsFlexible(i) ? axis.sizes[i] : limits[i]);
	}
	else
	{
		float free_space = axis.available - axis.GetTotalSize();
		while (free_space > 0.01f)
		{
			const auto CanGrow = [&](size_t i) { return !IsFlexible(i) && axis.sizes[i] < limits[i]; };
			int num_growing = 0;
			for (size_t i = 0; i < num_tracks; i++)
				num_growing += int(CanGrow(i));
			if (num_growing == 0)
				break;
			const float share = free_space / float(num_growing);
			for (size_t i = 0; i < num_tracks; i++)
			{
				if (!CanGrow(i))
					continue;
				const float growth = Math::Min(share, limits[i] - axis.sizes[i]);
				axis.sizes[i] = (growth < share ? limits[i] : axis.sizes[i] + growth);
				free_space -= growth;
			}
		}
	}

	GrowFractionalTracks(axis, items, axis_index, contribution);

	if (stretch && axis.available >= 0.f)
	{
		const auto CanStretch = [&](size_t i) {
			return !tracks[i].fit_content && HasIntrinsicMax(i) && tracks[i].max.type == GridTrackSize::Type::Auto;
		};
		int num_stretched = 0;
		for (size_t i = 0; i < num_tracks; i++)
			num_stretched += int(CanStretch(i));
		const float share = Math::Max(axis.available - axis.GetTotalSize(), 0.f) / Math::Max((float)num_stretched, 1.f);
		for (size_t i = 0; i < num_tracks; i++)
			axis.sizes[i] += (CanStretch(i) ? share : 0.f);
	}
}

static void AlignTracks(GridAxis& axis, float container_size, Style::AlignContent alignment)
{
	using Style::AlignContent;

	const float num_tracks = (float)axis.sizes.size();
	const float free_space = container_size - axis.GetTotalSize();
	float cursor = 0.f;
	float spacing = axis.gap;

	switch (alignment)
	{
	case AlignContent::FlexStart:
	case AlignContent::Stretch: break;
	case AlignContent::FlexEnd: cursor = free_space; break;
	case AlignContent::Center: cursor = 0.5f * free_space; break;
	case AlignContent::SpaceBetween:
		if (num_tracks > 1.f)
			spacing += Math::Max(free_space, 0.f) / (num_tracks - 1.f);
		break;
	case AlignContent::SpaceAround:
		cursor = 0.5f * Math::Max(free_space, 0.f) / num_tracks;
		spacing += 2.f * cursor;
		break;
	case AlignContent::SpaceEvenly:
		cursor = Math::Max(free_space, 0.f) / (num_tracks + 1.f);
		spacing += cursor;
		break;
	}

	axis.offsets.clear();
	for (float size : axis.sizes)
	{
		axis.offsets.push_back(cursor);
		cursor += size + spacing;
	}
}

UniquePtr<LayoutBox> GridFormattingContext::Format(ContainerBox* parent_container, Element* element, const Box* override_initial_box)
{
	RMLUI_ZoneScopedC(0x4FAFAF);
	auto grid_container_box = MakeUnique<GridContainer>(element, parent_container);

	ElementScroll* element_scroll = element->GetElementScroll();
	const ComputedValues& computed = element->GetComputedValues();

	const Vector2f containing_block = LayoutDetails::GetContainingBlock(parent_container, element->GetPosition()).size;
	RMLUI_ASSERT(containing_block.x >= 0.f);

	// Build the initial box as specified by the grid's style, as if it was a normal block element.
	Box& box = grid_container_box->GetBox();
	if (override_initial_box)
		box = *override_initial_box;
	else
		LayoutDetails::BuildBox(box, containing_block, element, BuildBoxMode::Block);

	// Start with any auto-scrollbars off.
	grid_container_box->ResetScrollbars(box);

	GridFormattingContext context;
	context.grid_container_box = grid_container_box.get();
	context.element_grid = element;

	LayoutDetails::GetMinMaxWidth(context.grid_min_size.x, context.grid_max_size.x, computed, box, containing_block.x);
	LayoutDetails::GetMinMaxHeight(context.grid_min_size.y, context.grid_max_size.y, computed, box, containing_block.y);

	const Vector2f box_content_size = box.GetSize();
	const bool auto_height = (box_content_size.y < 0.0f);

	context.grid_content_offset = box.GetPosition();

	for (int layout_iteration = 0; layout_iteration < 3; layout_iteration++)
	{
		// One or both scrollbars can be enabled between iterations.
		const Vector2f scrollbar_size = {
			element_scroll->GetScrollbarSize(ElementScroll::VERTICAL),
			element_scroll->GetScrollbarSize(ElementScroll::HORIZONTAL),
		};

		context.grid_available_content_size = Math::Max(box_content_size - scrollbar_size, Vector2f(0.f));
		if (auto_height)
			context.grid_available_content_size.y = -1.f;

		Vector2f resulting_content_size, visible_overflow_size, scrollable_content_size;
		float baseline = 0.f;
		context.Format(resulting_content_size, visible_overflow_size, scrollable_content_size, baseline);

		// Catch overflow before our height becomes fixed, see the flex formatting context for details.
		if (auto_height && !grid_container_box->CatchOverflow(visible_overflow_size, scrollable_content_size, box, context.grid_max_size.y))
			continue;

		// Output the size of the formatted grid. The width is determined as a normal block box so we don't need to change that.
		Vector2f formatted_content_size = box_content_size;
		if (auto_height)
			formatted_content_size.y = resulting_content_size.y + scrollbar_size.y;

		Box sized_box = box;
		sized_box.SetContent(formatted_content_size);

		// Change the grid baseline coordinates to the element baseline, which is defined as the distance from the element's bottom margin edge.
		const float element_baseline =
			sized_box.GetSizeAcross(BoxDirection::Vertical, BoxArea::Border) + sized_box.GetEdge(BoxArea::Margin, BoxEdge::Bottom) - baseline;

		// Close the box, and break out of the loop if it did not produce any new scrollbars, otherwise continue to format the grid again.
		if (grid_container_box->Close(visible_overflow_size, scrollable_content_size, sized_box, element_baseline))
			break;
	}

	return grid_container_box;
}

Vector2f GridFormattingContext::GetMaxContentSize(Element* element)
{
	// A large but finite number is used here, since layouting doesn't always work well with infinities.
	RootBox root(Vector2f(10000.f, 10000.f));
	auto grid_container_box = MakeUnique<GridContainer>(element, &root);

	GridFormattingContext context;
	context.grid_container_box = grid_container_box.get();
	context.element_grid = element;
	context.grid_available_content_size = Vector2f(-1, -1);
	context.grid_max_size = Vector2f(FLT_MAX, FLT_MAX);

	Vector2f resulting_content_size, visible_overflow_size, scrollable_content_size;
	float baseline = 0.f;
	context.Format(resulting_content_size, visible_overflow_size, scrollable_content_size, baseline);
	return resulting_content_size;
}

void GridFormattingContext::Format(Vector2f& resulting_content_size, Vector2f& visible_overflow_size, Vector2f& scrollable_content_size,
	float& baseline) const
{
	const ComputedValues& computed_grid = element_grid->GetComputedValues();
	const ElementStyle* style_grid = element_grid->GetStyle();

	Array<GridAxis, 2> axes;
	GridAxis& columns = axes[0];
	GridAxis& rows = axes[1];
	columns.available = grid_available_content_size.x;
	rows.available = grid_available_content_size.y;
	columns.gap = ResolveValue(computed_grid.column_gap(), Math::Max(columns.available, 0.f));
	rows.gap = ResolveValue(computed_grid.row_gap(), Math::Max(rows.available, 0.f));

	// -- Build the explicit grid --
	GridAreas areas;
	ParseGridAreas(areas, style_grid->GetLocalString(PropertyId::GridTemplateAreas));
	BuildExplicitTracks(columns, element_grid, PropertyId::GridTemplateColumns, PropertyId::GridAutoColumns, areas.num_columns);
	BuildExplicitTracks(rows, element_grid, PropertyId::GridTemplateRows, PropertyId::GridAutoRows, areas.num_rows);
	for (const GridArea& area : areas.areas)
	{
		columns.list.line_names[area.column_begin].push_back(area.name + "-start");
		columns.list.line_names[area.column_end].push_back(area.name + "-end");
		rows.list.line_names[area.row_begin].push_back(area.name + "-start");
		rows.list.line_names[area.row_end].push_back(area.name + "-end");
	}

	// -- Collect the grid items --
	const auto GetKeyword = [](Element* element, PropertyId id, int default_value) {
		const Property* property = element->GetStyle()->GetLocalPropertyWithResolvedVariables(id);
		return property && property->unit == Unit::KEYWORD ? property->Get<int>() : default_value;
	};
	const AlignSelf justify_items = (AlignSelf)GetKeyword(element_grid, PropertyId::JustifyItems, (int)AlignSelf::Stretch);
	const AlignSelf align_items = static_cast<AlignSelf>(static_cast<int>(computed_grid.align_items()) + 1);

	Vector<GridItem> items;
	for (Element* element : LayoutDetails::GetLayoutChildren(element_grid))
	{
		const ComputedValues& computed = element->GetComputedValues();
		if (computed.display() == Style::Display::None)
			continue;

		if (computed.position() == Style::Position::Absolute || computed.position() == Style::Position::Fixed)
		{
			ContainerBox* absolute_containing_block = LayoutDetails::GetContainingBlock(grid_container_box, computed.position()).container;
			absolute_containing_block->AddAbsoluteElement(element, {}, element_grid);
			continue;
		}
		if (computed.position() == Style::Position::Relative)
			grid_container_box->AddRelativeElement(element);

		const ElementStyle* style = element->GetStyle();
		const auto GetSpan = [&](const GridAxis& axis, PropertyId start_id, PropertyId end_id) {
			GridLine start, end;
			ParseGridLine(start, style->GetLocalString(start_id));
			ParseGridLine(end, style->GetLocalString(end_id));
			return ResolveSpan(axis, start, end);
		};

		GridItem item;
		item.element = element;
		item.spans[0] = GetSpan(columns, PropertyId::GridColumnStart, PropertyId::GridColumnEnd);
		item.spans[1] = GetSpan(rows, PropertyId::GridRowStart, PropertyId::GridRowEnd);
		item.alignment[0] = (AlignSelf)GetKeyword(element, PropertyId::JustifySelf, (int)AlignSelf::Auto);
		item.alignment[1] = computed.align_self();
		if (item.alignment[0] == AlignSelf::Auto)
			item.alignment[0] = justify_items;
		if (item.alignment[1] == AlignSelf::Auto)
			item.alignment[1] = align_items;
		items.push_back(std::move(item));
	}
	LayoutDetails::SortByOrder(items);

	// -- Place the items on the grid --
	constexpr int FlowColumn = 1;
	constexpr int FlowDense = 2;
	const int auto_flow = GetKeyword(element_grid, PropertyId::GridAutoFlow, 0);
	const int major = ((auto_flow & FlowColumn) ? 0 : 1);
	GridPlacement(items, major, (auto_flow & FlowDense) != 0, axes[1 - major].num_explicit).Place();

	for (int i = 0; i < 2; i++)
	{
		int num_tracks = axes[i].num_explicit;
		for (const GridItem& item : items)
			num_tracks = Math::Max(num_tracks, item.spans[i].GetEnd());
		AddImplicitTracks(axes[i], num_tracks);
		CollapseEmptyTracks(axes[i], items, i);
	}

	// -- Size the columns --
	const auto GetEdges = [](const Box& box, BoxDirection direction) { return box.GetSizeAcross(direction, BoxArea::Margin, BoxArea::Padding); };

	const auto GetMaxContentWidth = [&](const GridItem& item) {
		Box box;
		LayoutDetails::BuildBox(box, Vector2f(-1.f), item.element, BuildBoxMode::UnalignedBlock);
		float width = box.GetSize().x;
		if (width < 0.f)
		{
			float min_width, max_width;
			LayoutDetails::GetMinMaxWidth(min_width, max_width, item.element->GetComputedValues(), box, Math::Max(columns.available, 0.f));
			width = Math::Clamp(LayoutDetails::GetShrinkToFitWidth(item.element, Vector2f(-1.f)), min_width, max_width);
		}
		return width + GetEdges(box, BoxDirection::Horizontal);
	};

	const bool stretch_columns = !element_grid->GetLocalProperty(PropertyId::JustifyContent);
	SizeTracks(columns, element_grid, items, 0, stretch_columns,
		[&](const GridItem& item, bool minimum) { return minimum ? LayoutDetails::GetMinContentWidth(item.element) : GetMaxContentWidth(item); });

	// -- Size the rows --
	const auto IsStretched = [](const GridItem& item, int axis) {
		const ComputedValues& computed = item.element->GetComputedValues();
		const bool auto_margins =
			(axis == 0 ? computed.margin_left().type == Style::Margin::Auto || computed.margin_right().type == Style::Margin::Auto
					   : computed.margin_top().type == Style::Margin::Auto || computed.margin_bottom().type == Style::Margin::Auto);
		return item.alignment[axis] == AlignSelf::Stretch && !auto_margins;
	};

	const auto BuildItemBox = [&](GridItem& item, Vector2f area) {
		LayoutDetails::BuildBox(item.box, area, item.element, BuildBoxMode::UnalignedBlock);
		Vector2f size = item.box.GetSize();
		if (size.x < 0.f)
		{
			const float available_width = area.x - GetEdges(item.box, BoxDirection::Horizontal);
			float min_width, max_width;
			LayoutDetails::GetMinMaxWidth(min_width, max_width, item.element->GetComputedValues(), item.box, area.x);
			size.x = (IsStretched(item, 0) ? available_width
										   : Math::Min(GetMaxContentWidth(item) - GetEdges(item.box, BoxDirection::Horizontal), available_width));
			size.x = Math::Max(Math::Clamp(size.x, min_width, max_width), 0.f);
		}
		if (size.y < 0.f)
			size = LayoutDetails::ApplyAspectRatio(size, item.box, item.element);
		item.box.SetContent(size);
	};

	for (GridItem& item : items)
	{
		BuildItemBox(item, {columns.GetSpanSize(item.spans[0]), -1.f});
		item.content_height = item.box.GetSize().y;
		if (item.content_height < 0.f)
		{
			FormattingContext::FormatIndependent(grid_container_box, item.element, &item.box, FormattingContextType::Block);
			item.content_height = item.element->GetBox().GetSize().y;
		}
	}

	const auto SizeRows = [&] {
		SizeTracks(rows, element_grid, items, 1, computed_grid.align_content() == Style::AlignContent::Stretch,
			[&](const GridItem& item, bool minimum) {
				const ComputedValues& computed = item.element->GetComputedValues();
				float height = item.content_height;
				if (minimum && item.box.GetSize().y < 0.f && LayoutDetails::IsScrollContainer(computed.overflow_x(), computed.overflow_y()))
				{
					float max_height;
					LayoutDetails::GetMinMaxHeight(height, max_height, computed, item.box, Math::Max(rows.available, 0.f));
				}
				return height + GetEdges(item.box, BoxDirection::Vertical);
			});
	};
	SizeRows();

	const Vector2f used_size = {
		columns.available >= 0.f ? columns.available : columns.GetTotalSize(),
		rows.available >= 0.f ? rows.available : Math::Clamp(rows.GetTotalSize(), grid_min_size.y, grid_max_size.y),
	};
	if (rows.available < 0.f && used_size.y != rows.GetTotalSize())
	{
		rows.available = used_size.y;
		SizeRows();
	}

	AlignTracks(columns, used_size.x, stretch_columns ? Style::AlignContent::Stretch : (Style::AlignContent)computed_grid.justify_content());
	AlignTracks(rows, used_size.y, computed_grid.align_content());

	// -- Format the items --
	bool baseline_set = false;
	for (GridItem& item : items)
	{
		const Vector2f area_offset = {columns.offsets[item.spans[0].begin], rows.offsets[item.spans[1].begin]};
		const Vector2f area_end = {
			columns.offsets[item.spans[0].GetEnd() - 1] + columns.sizes[item.spans[0].GetEnd() - 1],
			rows.offsets[item.spans[1].GetEnd() - 1] + rows.sizes[item.spans[1].GetEnd() - 1],
		};
		const Vector2f area_size = area_end - area_offset;

		BuildItemBox(item, area_size);
		if (item.box.GetSize().y < 0.f)
		{
			float height = item.content_height;
			if (IsStretched(item, 1))
			{
				float min_height, max_height;
				LayoutDetails::GetMinMaxHeight(min_height, max_height, item.element->GetComputedValues(), item.box, area_size.y);
				height = Math::Max(Math::Clamp(area_size.y - GetEdges(item.box, BoxDirection::Vertical), min_height, max_height), 0.f);
			}
			item.box.SetContent({item.box.GetSize().x, height});
		}

		const ComputedValues& computed = item.element->GetComputedValues();
		const auto GetAlignedOffset = [&](int axis, Style::Margin margin_a, Style::Margin margin_b, BoxEdge edge, float outer_size) {
			const float free_space = area_size[axis] - outer_size;
			const float margin = item.box.GetEdge(BoxArea::Margin, edge);
			const bool auto_a = (margin_a.type == Style::Margin::Auto);
			const bool auto_b = (margin_b.type == Style::Margin::Auto);
			if (auto_a || auto_b)
				return margin + (auto_a ? Math::Max(free_space, 0.f) * (auto_b ? 0.5f : 1.f) : 0.f);
			switch (item.alignment[axis])
			{
			case AlignSelf::FlexEnd: return margin + free_space;
			case AlignSelf::Center: return margin + 0.5f * free_space;
			default: break;
			}
			return margin;
		};
		const Vector2f outer_size = item.box.GetSize(BoxArea::Margin);
		const Vector2f item_offset = area_offset +
			Vector2f{
				GetAlignedOffset(0, computed.margin_left(), computed.margin_right(), BoxEdge::Left, outer_size.x),
				GetAlignedOffset(1, computed.margin_top(), computed.margin_bottom(), BoxEdge::Top, outer_size.y),
			};

		UniquePtr<LayoutBox> item_layout_box =
			FormattingContext::FormatIndependent(grid_container_box, item.element, &item.box, FormattingContextType::Block);
		item.element->SetOffset(grid_content_offset + item_offset, element_grid);

		// The grid container baseline is simply set to the first grid item that has a baseline.
		if (!baseline_set && item_layout_box->GetBaselineOfLastLine(baseline))
		{
			baseline += grid_content_offset.y + item_offset.y;
			baseline_set = true;
		}

		// The item and its contents may overflow, propagate their border-box overflow to the grid container.
		visible_overflow_size = Math::Max(visible_overflow_size, item_offset + item_layout_box->GetVisibleOverflowSize());

		// Return the margin size of the direct grid items, so that we can scroll over to them with their full margin visible.
		const Vector2f margin_bottom_right = {item.box.GetEdge(BoxArea::Margin, BoxEdge::Right), item.box.GetEdge(BoxArea::Margin, BoxEdge::Bottom)};
		scrollable_content_size = Math::Max(scrollable_content_size, item_offset + item.box.GetSize(BoxArea::Border) + margin_bottom_right);
	}

	resulting_content_size = used_size;
}

} // namespace Rml
