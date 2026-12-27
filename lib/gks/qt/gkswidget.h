#ifndef _GKSWIDGET_H_
#define _GKSWIDGET_H_

#include <QtGlobal>
#if QT_VERSION >= 0x050000
#include <QtWidgets/QWidget>
#else
#include <QtGui/QWidget>
#endif
#include <QtCore/QElapsedTimer>
#include <QtCore/QMutex>
#include <QtCore/QPointF>
#include <QtGui/QTransform>

#include "gkscore.h"

struct ws_state_list_t;

class GKSWidget : public QWidget
{
  Q_OBJECT

public:
  GKSWidget(QWidget *parent = 0);
  virtual ~GKSWidget();

  static void inqdspsize(double *mwidth, double *mheight, int *width, int *height);
  static const QSize &frame_decoration_size();

  void sampleLocator(double *x, double *y);

public slots:
  void interpret(char *dl);

signals:
  void rendererChanged(QString renderer_string);

protected:
  void paintEvent(QPaintEvent *event);
  void resizeEvent(QResizeEvent *event);
  void keyPressEvent(QKeyEvent *event);
  void wheelEvent(QWheelEvent *event);
  void mousePressEvent(QMouseEvent *event);
  void mouseMoveEvent(QMouseEvent *event);
  void mouseReleaseEvent(QMouseEvent *event);
  void mouseDoubleClickEvent(QMouseEvent *event);
  void set_window_size_from_dl();

private:
  bool is_mapped;
  bool resize_requested_by_application;
  char *dl;
  static QSize frame_decoration_size_;
  QString renderer_string;
  ws_state_list_t *widget_state_list;
  gks_state_list_t gks_state;

  /* The view is the visible part of the plot. It only affects the display and is not known to the application.
   * `view_origin` is its top left corner in fractions of the widget size, so it is independent of resizing. */
  double view_zoom;
  QPointF view_origin;
  bool is_panning;
  QPointF last_mouse_pos;
  QElapsedTimer locator_timer;

  void render();
  void setView(double zoom, const QPointF &origin);
  QTransform viewTransform() const;
  bool isLocatorInUse() const;
  int x, y;
  int window_number;
};

#endif
