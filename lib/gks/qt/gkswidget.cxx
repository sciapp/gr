#if defined(NO_QT5)
#define NO_QT
#endif

#ifndef NO_QT

#include <QtGlobal>
#if QT_VERSION >= 0x050000
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtWidgets/QWidget>
#include <QtWidgets/QMainWindow>
#else
#include <QtGui/QApplication>
#include <QtGui/QDesktopWidget>
#include <QtGui/QWidget>
#include <QtGui/QMainWindow>
#endif
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QCursor>
#include <QtGui/QMouseEvent>
#include <QtGui/QResizeEvent>
#include <QtGui/QWheelEvent>
#include <QtGui/QImage>
#include <QtGui/QPicture>
#include <QIcon>
#include <QProcessEnvironment>

#endif

#define QT_NAME_STRING "Qt5"
#define QT_PLUGIN_ENTRY_NAME gksqt

#include "qtplugin_impl.cxx"

#include "gkswidget.h"


#define MAX_VIEW_ZOOM 100.0
/* Mouse buttons belong to the application if it sampled the locator within this time (in milliseconds) */
#define LOCATOR_TIMEOUT 1000

QSize GKSWidget::frame_decoration_size_ = QSize();

static QPointF mouse_position(const QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  return event->position();
#else
  return QPointF(event->pos());
#endif
}

static void create_pixmap(ws_state_list *p)
{
  p->pixmap = new QPixmap(p->width * p->device_pixel_ratio, p->height * p->device_pixel_ratio);
#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
  p->pixmap->setDevicePixelRatio(p->device_pixel_ratio);
#endif
  p->pixmap->fill(Qt::white);

  p->painter = std::unique_ptr<ProxyPainter>(new ProxyPainter(*p->pixmap, *p->paint_device));
  p->painter->setClipRect(0, 0, p->width, p->height);

  get_paint_device();
}

static void resize_pixmap(int width, int height)
{
  if (p->width != width || p->height != height)
    {
      p->width = width;
      p->height = height;

      if (p->pixmap)
        {
          p->painter.reset();
          delete p->pixmap;

          p->pixmap = new QPixmap(p->width * p->device_pixel_ratio, p->height * p->device_pixel_ratio);
#if QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
          p->pixmap->setDevicePixelRatio(p->device_pixel_ratio);
#endif
          p->pixmap->fill(Qt::white);

          p->painter = std::unique_ptr<ProxyPainter>(new ProxyPainter(*p->pixmap, *p->paint_device));
          p->painter->setClipRect(0, 0, p->width, p->height);
        }
    }
}

GKSWidget::GKSWidget(QWidget *parent)
    : QWidget(parent), is_mapped(false), resize_requested_by_application(false), dl(NULL), view_zoom(1.0),
      view_origin(0.0, 0.0), is_panning(false)
{
  memset(&gks_state, 0, sizeof(gks_state));
  widget_state_list = new ws_state_list;
  p = widget_state_list;
  x = y = 0;
  window_number = 0;

#if QT_VERSION >= QT_VERSION_CHECK(5, 6, 0)
  p->device_pixel_ratio = this->devicePixelRatioF();
#elif QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
  p->device_pixel_ratio = this->devicePixelRatio();
#else
  p->device_pixel_ratio = 1;
#endif
  p->device_dpi_x = this->physicalDpiX();
  p->device_dpi_y = this->physicalDpiY();
  p->width = 500;
  p->height = 500;
  p->mwidth = (double)p->width / p->device_dpi_x * 0.0254;
  p->mheight = (double)p->height / p->device_dpi_y * 0.0254;
  p->nominal_size = 1.0;

  initialize_data();

  setMinimumSize(2, 2);
  resize(p->width, p->height);
  setWindowTitle(tr("GKS QtTerm"));
  setWindowIcon(QIcon(":/images/gksqt.png"));

  std::string gks_qt_prevent_resize =
      QProcessEnvironment::systemEnvironment().value("GKS_QT_PREVENT_RESIZE").toLower().toStdString();
  if (!gks_qt_prevent_resize.empty())
    {
      p->prevent_resize_by_dl =
          gks_qt_prevent_resize == "1" || gks_qt_prevent_resize == "true" || gks_qt_prevent_resize == "on";
    }

  p->window_stays_on_top = QProcessEnvironment::systemEnvironment().value("GKS_QT_WINDOW_STAYS_ON_TOP") != nullptr;
}

GKSWidget::~GKSWidget()
{
  /* The painter must be destroyed before its paint device */
  widget_state_list->painter.reset();
  delete widget_state_list->pixmap;
  if (p == widget_state_list) p = &p_;
  delete widget_state_list;
  delete[] dl;
}

void GKSWidget::paintEvent(QPaintEvent *)
{
  if (!frame_decoration_size_.isValid() && !(frameGeometry().size() - size()).isNull())
    {
      /* Before the widget is visible `frameGeometry().size()` and `size` are identical
       * -> Only the `paintEvent` can be used reliably to get the window decoration size */
      frame_decoration_size_ = frameGeometry().size() - size();
    }
  if (dl)
    {
      QPainter painter(this);
      render();
      painter.drawPixmap(0, 0, *(p->pixmap));
      if (p->memory_plugin_wstype)
        {
          QString renderer_string("");
          if (p->memory_plugin_wstype == 143)
            {
              renderer_string = "cairo";
            }
          else if (p->memory_plugin_wstype == 173)
            {
              renderer_string = "agg";
            }
          if (this->renderer_string != renderer_string)
            {
              this->renderer_string = renderer_string;
              emit(rendererChanged(renderer_string));
            }
        }
    }
}

void GKSWidget::render()
{
  const bool only_background = dl_contains_only_background_fctid(dl);

  /* The renderer uses global state, so switch to the state of this widget */
  p = widget_state_list;
  *gkss = gks_state;

  for (int i = 0; i < 2; i++)
    {
      const QPixmap *pixmap = p->pixmap;
      /* A frozen background already contains the transformed plot and must not be transformed again */
      const bool use_view = view_zoom > 1.0 && !only_background && !p->painter->hasBackground();

      if (!only_background)
        {
          p->pixmap->fill(Qt::white);
          /* The painter still has the clipping region of the previous frame, which depends on the previous view */
          p->painter->setClipRect(0, 0, p->width, p->height);
        }
      if (use_view)
        {
          p->painter->setTransform(viewTransform());
        }
      interp(dl);
      p->painter->resetTransform();
      /* If the display list changed the size of the window, the pixmap was replaced and the transformation got lost */
      if (!use_view || p->pixmap == pixmap) break;
    }

  gks_state = *gkss;
}

QTransform GKSWidget::viewTransform() const
{
  return QTransform(view_zoom, 0, 0, view_zoom, -view_origin.x() * width() * view_zoom,
                    -view_origin.y() * height() * view_zoom);
}

void GKSWidget::setView(double zoom, const QPointF &origin)
{
  view_zoom = max(1.0, min(zoom, MAX_VIEW_ZOOM));
  /* Do not move the plot out of the window */
  const double max_origin = 1.0 - 1.0 / view_zoom;
  view_origin = QPointF(max(0.0, min(origin.x(), max_origin)), max(0.0, min(origin.y(), max_origin)));
  update();
}

bool GKSWidget::isLocatorInUse() const
{
  return locator_timer.isValid() && locator_timer.elapsed() < LOCATOR_TIMEOUT;
}

void GKSWidget::sampleLocator(double *x, double *y)
{
  const QPoint pos = mapFromGlobal(QCursor::pos());

  /* The application expects coordinates of the plot, regardless of the visible part */
  *x = view_origin.x() + (double)pos.x() / width() / view_zoom;
  *y = 1.0 - (view_origin.y() + (double)pos.y() / height() / view_zoom);
  locator_timer.start();
}

void GKSWidget::wheelEvent(QWheelEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
  const QPointF pos = event->position();
  const double delta = event->angleDelta().y();
#elif QT_VERSION >= QT_VERSION_CHECK(5, 0, 0)
  const QPointF pos = event->posF();
  const double delta = event->angleDelta().y();
#else
  const QPointF pos = event->pos();
  const double delta = event->delta();
#endif

  /* Keep the point below the mouse cursor, one step of a usual mouse wheel is 120 */
  const double zoom = max(1.0, min(view_zoom * pow(1.2, delta / 120.0), MAX_VIEW_ZOOM));
  const double shift = 1.0 / view_zoom - 1.0 / zoom;
  setView(zoom, view_origin + QPointF(pos.x() / width() * shift, pos.y() / height() * shift));
  event->accept();
}

void GKSWidget::mousePressEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && view_zoom > 1.0 && !isLocatorInUse())
    {
      is_panning = true;
      last_mouse_pos = mouse_position(event);
      setCursor(Qt::ClosedHandCursor);
    }
}

void GKSWidget::mouseMoveEvent(QMouseEvent *event)
{
  if (is_panning)
    {
      const QPointF pos = mouse_position(event);
      const QPointF delta = pos - last_mouse_pos;
      last_mouse_pos = pos;
      setView(view_zoom, view_origin - QPointF(delta.x() / width() / view_zoom, delta.y() / height() / view_zoom));
    }
}

void GKSWidget::mouseReleaseEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && is_panning)
    {
      is_panning = false;
      unsetCursor();
    }
}

void GKSWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
  if (event->button() == Qt::LeftButton && !isLocatorInUse()) setView(1.0, QPointF(0.0, 0.0));
}

void GKSWidget::keyPressEvent(QKeyEvent *event)
{
  p = widget_state_list;

  double mwidth, mheight;
  int width, height;

  if (event->key() == Qt::Key_F)
    {
      inqdspsize(&mwidth, &mheight, &width, &height);

      if (window_number == 0)
        {
          QRect rect = geometry();
          x = rect.x() + p->width;
          y = rect.y();
        }
      else
        {
          x += 30;
          y += 30;
        }
      if (x > width - p->width) x = 52;
      if (y > height - p->height) y = 52;

      QMainWindow *window = new QMainWindow(this);
      window_number++;
      window->setWindowTitle(tr("GKS QtTerm ") + QString::number(window_number));
      window->setFixedSize(QSize(p->width, p->height));
      window->setGeometry(QRect(x, y, p->width, p->height));
      window->setAttribute(Qt::WA_ShowWithoutActivating);

      QPalette palette;
      palette.setBrush(QPalette::Window, QBrush(*p->pixmap));
      window->setPalette(palette);
      window->show();

      raise();
    }
}

void GKSWidget::resizeEvent(QResizeEvent *event)
{
  p = widget_state_list;
  p->mwidth = (double)width() / p->device_dpi_x * 0.0254;
  p->mheight = (double)height() / p->device_dpi_y * 0.0254;
  p->nominal_size = min(width(), height()) / 500.0;
  resize_pixmap(nint(width()), nint(height()));
  // Ignore the initial resize event (in this case `width()` and `height()` of the oldSize are `-1`))
  if ((event->oldSize().width() > 0 && event->oldSize().height() > 0) && !resize_requested_by_application)
    {
      p->prevent_resize_by_dl = true;
    }
  resize_requested_by_application = false;
}

void GKSWidget::set_window_size_from_dl()
{
  p = widget_state_list;
  int sp = 0, *len, *f;
  double *vp;
  len = (int *)(dl + sp);
  while (*len)
    {
      f = (int *)(dl + sp + sizeof(int));
      if (*f == 55)
        {
          vp = (double *)(dl + sp + 3 * sizeof(int));
          p->mwidth = vp[1] - vp[0];
          p->width = nint(p->device_dpi_x * p->mwidth / 0.0254);
          if (p->width < 2)
            {
              p->width = 2;
              p->mwidth = (double)p->width / p->device_dpi_x * 0.0254;
            }

          p->mheight = vp[3] - vp[2];
          p->height = nint(p->device_dpi_y * p->mheight / 0.0254);
          if (p->height < 2)
            {
              p->height = 2;
              p->mheight = (double)p->height / p->device_dpi_y * 0.0254;
            }
          resize_requested_by_application = true;
        }
      sp += *len;
      len = (int *)(dl + sp);
    }
  if (resize_requested_by_application)
    {
      resize(p->width, p->height);
    }
}

void GKSWidget::interpret(char *dl)
{
  p = widget_state_list;
  delete[] this->dl;
  this->dl = dl;

  if (!p->prevent_resize_by_dl)
    {
      set_window_size_from_dl();
    }
  if (!is_mapped)
    {
      is_mapped = true;
      create_pixmap(p);
      if (p->window_stays_on_top)
        {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
          setWindowFlags(windowFlags() | Qt::WindowStaysOnTopHint);
#else
          setWindowFlag(Qt::WindowStaysOnTopHint, true);
#endif
          setAttribute(Qt::WA_ShowWithoutActivating, true);
        }
      show();
    }

  repaint();
}

void GKSWidget::inqdspsize(double *mwidth, double *mheight, int *width, int *height)
{
  /* forward call to internally included copy of qtplugin_impl.cxx */
  ::inqdspsize(mwidth, mheight, width, height);
}

const QSize &GKSWidget::frame_decoration_size()
{
  return frame_decoration_size_;
}
