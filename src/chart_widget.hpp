#pragma once

#include <gtk/gtk.h>

#include <ctime>
#include <string>
#include <vector>

namespace apc {

struct ChartPoint {
  std::time_t timestamp = 0;
  double value = 0.0;
};

struct ChartThreshold {
  double value = 0.0;
  std::string label;
  double r = 0.9, g = 0.6, b = 0.1;
};

class ChartWidget {
 public:
  ChartWidget(std::string title, std::string unit, double r, double g, double b);
  ~ChartWidget();

  ChartWidget(const ChartWidget&) = delete;
  ChartWidget& operator=(const ChartWidget&) = delete;

  GtkWidget* widget() const { return container_; }

  void set_y_bounds(double min_y, double max_y, bool auto_scale = false);
  void set_thresholds(std::vector<ChartThreshold> thresholds);
  void set_data(std::vector<ChartPoint> points);

 private:
  static void on_draw(GtkDrawingArea* area, cairo_t* cr, int width, int height,
                      gpointer user_data);
  void draw(cairo_t* cr, int width, int height);

  GtkWidget* container_ = nullptr;
  GtkWidget* title_label_ = nullptr;
  GtkWidget* stats_label_ = nullptr;
  GtkWidget* drawing_area_ = nullptr;

  std::string title_;
  std::string unit_;
  double r_, g_, b_;

  double min_y_ = 0.0;
  double max_y_ = 100.0;
  bool auto_scale_ = true;

  std::vector<ChartThreshold> thresholds_;
  std::vector<ChartPoint> points_;
};

}  // namespace apc
