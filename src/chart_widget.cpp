#include "chart_widget.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace apc {

ChartWidget::ChartWidget(std::string title, std::string unit, double r, double g, double b)
    : title_(std::move(title)), unit_(std::move(unit)), r_(r), g_(g), b_(b) {
  container_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
  gtk_widget_add_css_class(container_, "chart-card");

  GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  title_label_ = gtk_label_new(title_.c_str());
  gtk_widget_add_css_class(title_label_, "heading");
  gtk_widget_set_halign(title_label_, GTK_ALIGN_START);
  gtk_widget_set_hexpand(title_label_, TRUE);

  stats_label_ = gtk_label_new("Aguardando amostras...");
  gtk_widget_add_css_class(stats_label_, "caption");
  gtk_widget_add_css_class(stats_label_, "dim-label");
  gtk_widget_add_css_class(stats_label_, "mono-value");
  gtk_widget_set_halign(stats_label_, GTK_ALIGN_END);

  gtk_box_append(GTK_BOX(header), title_label_);
  gtk_box_append(GTK_BOX(header), stats_label_);
  gtk_box_append(GTK_BOX(container_), header);

  drawing_area_ = gtk_drawing_area_new();
  gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(drawing_area_), 175);
  gtk_widget_set_hexpand(drawing_area_, TRUE);
  gtk_widget_set_vexpand(drawing_area_, FALSE);
  gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(drawing_area_), on_draw, this, nullptr);
  gtk_box_append(GTK_BOX(container_), drawing_area_);
}

ChartWidget::~ChartWidget() = default;

void ChartWidget::set_y_bounds(double min_y, double max_y, bool auto_scale) {
  min_y_ = min_y;
  max_y_ = max_y;
  auto_scale_ = auto_scale;
  gtk_widget_queue_draw(drawing_area_);
}

void ChartWidget::set_thresholds(std::vector<ChartThreshold> thresholds) {
  thresholds_ = std::move(thresholds);
  gtk_widget_queue_draw(drawing_area_);
}

void ChartWidget::set_data(std::vector<ChartPoint> points) {
  points_ = std::move(points);

  if (points_.empty()) {
    gtk_label_set_text(GTK_LABEL(stats_label_), "Aguardando amostras...");
  } else {
    double mn = points_[0].value;
    double mx = points_[0].value;
    for (const auto& p : points_) {
      mn = std::min(mn, p.value);
      mx = std::max(mx, p.value);
    }
    double cur = points_.back().value;
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << "Atual: " << cur << " " << unit_
        << "  •  Mín: " << mn << "  •  Máx: " << mx << " " << unit_;
    gtk_label_set_text(GTK_LABEL(stats_label_), oss.str().c_str());
  }

  gtk_widget_queue_draw(drawing_area_);
}

void ChartWidget::on_draw(GtkDrawingArea* /*area*/, cairo_t* cr, int width, int height,
                          gpointer user_data) {
  auto* self = static_cast<ChartWidget*>(user_data);
  self->draw(cr, width, height);
}

void ChartWidget::draw(cairo_t* cr, int width, int height) {
  if (width < 60 || height < 40) return;

  GdkRGBA fg {};
  gtk_widget_get_color(drawing_area_, &fg);

  const double pad_l = 52.0;
  const double pad_r = 16.0;
  const double pad_t = 12.0;
  const double pad_b = 26.0;

  const double plot_w = std::max(10.0, width - pad_l - pad_r);
  const double plot_h = std::max(10.0, height - pad_t - pad_b);

  // Determine Y range
  double y_min = min_y_;
  double y_max = max_y_;
  if (auto_scale_ && !points_.empty()) {
    double mn = points_[0].value;
    double mx = points_[0].value;
    for (const auto& p : points_) {
      mn = std::min(mn, p.value);
      mx = std::max(mx, p.value);
    }
    for (const auto& th : thresholds_) {
      mn = std::min(mn, th.value);
      mx = std::max(mx, th.value);
    }
    double span = std::max(4.0, mx - mn);
    y_min = std::floor(mn - span * 0.15);
    y_max = std::ceil(mx + span * 0.15);
    if (min_y_ >= 0.0 && y_min < 0.0) y_min = 0.0;
  }
  if (y_max <= y_min + 0.1) y_max = y_min + 10.0;

  auto map_y = [&](double v) {
    double norm = (v - y_min) / (y_max - y_min);
    norm = std::clamp(norm, 0.0, 1.0);
    return pad_t + plot_h * (1.0 - norm);
  };

  // Horizontal grid lines + Y labels
  cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
  cairo_set_font_size(cr, 10.5);

  const int grid_steps = 4;
  for (int i = 0; i <= grid_steps; ++i) {
    double frac = static_cast<double>(i) / grid_steps;
    double val = y_min + (y_max - y_min) * (1.0 - frac);
    double y = pad_t + plot_h * frac;

    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.10);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, pad_l, y);
    cairo_line_to(cr, pad_l + plot_w, y);
    cairo_stroke(cr);

    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f", val);
    cairo_text_extents_t ext {};
    cairo_text_extents(cr, buf, &ext);
    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.65);
    cairo_move_to(cr, pad_l - ext.width - 8.0, y + ext.height * 0.5);
    cairo_show_text(cr, buf);
  }

  // Threshold dashed lines
  double dashes[] = {5.0, 4.0};
  for (const auto& th : thresholds_) {
    if (th.value < y_min || th.value > y_max) continue;
    double y = map_y(th.value);
    cairo_save(cr);
    cairo_set_dash(cr, dashes, 2, 0.0);
    cairo_set_source_rgba(cr, th.r, th.g, th.b, 0.65);
    cairo_set_line_width(cr, 1.2);
    cairo_move_to(cr, pad_l, y);
    cairo_line_to(cr, pad_l + plot_w, y);
    cairo_stroke(cr);

    if (!th.label.empty()) {
      cairo_set_dash(cr, nullptr, 0, 0.0);
      cairo_set_font_size(cr, 9.5);
      cairo_move_to(cr, pad_l + 6.0, std::max(pad_t + 10.0, y - 3.0));
      cairo_show_text(cr, th.label.c_str());
    }
    cairo_restore(cr);
  }

  if (points_.size() < 2) {
    cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.55);
    cairo_set_font_size(cr, 12.0);
    const char* msg = points_.empty() ? "Coletando dados do no-break..."
                                      : "Aguardando próxima amostra para traçar curva...";
    cairo_text_extents_t ext {};
    cairo_text_extents(cr, msg, &ext);
    cairo_move_to(cr, pad_l + (plot_w - ext.width) * 0.5, pad_t + plot_h * 0.5);
    cairo_show_text(cr, msg);
    return;
  }

  std::time_t t_min = points_.front().timestamp;
  std::time_t t_max = points_.back().timestamp;
  double t_span = std::max(1.0, static_cast<double>(t_max - t_min));

  auto map_x = [&](std::time_t ts) {
    return pad_l + plot_w * (static_cast<double>(ts - t_min) / t_span);
  };

  // Area fill gradient under curve
  cairo_save(cr);
  cairo_move_to(cr, map_x(points_.front().timestamp), pad_t + plot_h);
  for (const auto& p : points_) {
    cairo_line_to(cr, map_x(p.timestamp), map_y(p.value));
  }
  cairo_line_to(cr, map_x(points_.back().timestamp), pad_t + plot_h);
  cairo_close_path(cr);

  cairo_pattern_t* grad = cairo_pattern_create_linear(0.0, pad_t, 0.0, pad_t + plot_h);
  cairo_pattern_add_color_stop_rgba(grad, 0.0, r_, g_, b_, 0.30);
  cairo_pattern_add_color_stop_rgba(grad, 1.0, r_, g_, b_, 0.02);
  cairo_set_source(cr, grad);
  cairo_fill(cr);
  cairo_pattern_destroy(grad);
  cairo_restore(cr);

  // Main line stroke
  cairo_save(cr);
  cairo_set_source_rgba(cr, r_, g_, b_, 0.95);
  cairo_set_line_width(cr, 2.2);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  for (size_t i = 0; i < points_.size(); ++i) {
    double x = map_x(points_[i].timestamp);
    double y = map_y(points_[i].value);
    if (i == 0) cairo_move_to(cr, x, y);
    else cairo_line_to(cr, x, y);
  }
  cairo_stroke(cr);

  // Highlight latest sample point
  double lx = map_x(points_.back().timestamp);
  double ly = map_y(points_.back().value);
  cairo_arc(cr, lx, ly, 4.0, 0.0, 2.0 * M_PI);
  cairo_fill(cr);
  cairo_restore(cr);

  // X-axis timestamps (start, mid, end)
  cairo_set_font_size(cr, 10.0);
  cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, 0.65);
  const int x_ticks = 4;
  for (int i = 0; i <= x_ticks; ++i) {
    double frac = static_cast<double>(i) / x_ticks;
    std::time_t ts = t_min + static_cast<std::time_t>(t_span * frac);
    std::tm tm_val {};
    localtime_r(&ts, &tm_val);
    char buf[16];
    std::strftime(buf, sizeof(buf), "%H:%M:%S", &tm_val);

    cairo_text_extents_t ext {};
    cairo_text_extents(cr, buf, &ext);
    double x = pad_l + plot_w * frac;
    if (i == 0) {
      cairo_move_to(cr, x, height - 6.0);
    } else if (i == x_ticks) {
      cairo_move_to(cr, x - ext.width, height - 6.0);
    } else {
      cairo_move_to(cr, x - ext.width * 0.5, height - 6.0);
    }
    cairo_show_text(cr, buf);
  }
}

}  // namespace apc
