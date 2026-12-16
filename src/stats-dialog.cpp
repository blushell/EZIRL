#include <QDockWidget>
#include <QMainWindow>
#include <QWidget>
#include <QLabel>
#include <QGridLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QTimer>
#include <QFont>
#include <QPalette>
#include <QApplication>
#include <QShowEvent>

#include <obs-frontend-api.h>
#include <util/platform.h>

#include "stats-dialog.hpp"

extern "C" {
#include "irl-source.h"
}

/* ---- helpers ---- */

static QString fmt_bytes(uint64_t b)
{
	if (b < 1024)
		return QString("%1 B").arg(b);
	if (b < 1024ULL * 1024)
		return QString("%1 KB").arg(b / 1024.0, 0, 'f', 1);
	if (b < 1024ULL * 1024 * 1024)
		return QString("%1 MB").arg(b / (1024.0 * 1024.0), 0, 'f', 1);
	return QString("%1 GB").arg(b / (1024.0 * 1024.0 * 1024.0), 0, 'f',
				    2);
}

static QString fmt_bitrate(int64_t kbps)
{
	if (kbps <= 0)
		return "-";
	if (kbps < 1000)
		return QString("%1 kbps").arg(kbps);
	return QString("%1 Mbps").arg(kbps / 1000.0, 0, 'f', 1);
}

static QString fmt_uptime(uint64_t start_ns)
{
	if (!start_ns)
		return "-";
	uint64_t now = os_gettime_ns();
	uint64_t sec = (now > start_ns) ? (now - start_ns) / 1000000000ULL : 0;
	int h = (int)(sec / 3600);
	int m = (int)((sec % 3600) / 60);
	int s = (int)(sec % 60);
	return QString("%1:%2:%3")
		.arg(h, 2, 10, QChar('0'))
		.arg(m, 2, 10, QChar('0'))
		.arg(s, 2, 10, QChar('0'));
}

/* ---- widget ---- */

static const char *status_colors[] = {"#888888", "#e0a020", "#20c040",
				      "#e04040"};

class StreamStatsWidget : public QWidget {
public:
	StreamStatsWidget(bool is_de, QWidget *parent = nullptr)
		: QWidget(parent),
		  m_de(is_de)
	{
		setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
		buildUI();

		m_timer = new QTimer(this);
		/* A dock that is closed or behind another tab has nothing to
		 * show; showEvent() catches it up when it reappears */
		QObject::connect(m_timer, &QTimer::timeout, [this]() {
			if (isVisible())
				refresh();
		});
		m_timer->start(500);
		refresh();
	}

private:
	bool m_de;
	QLabel *m_dot, *m_status;
	QLabel *m_lbls[4], *m_vals[4];
	QLabel *m_videoLine, *m_audioLine, *m_serverLine, *m_ipLine;
	QTimer *m_timer;
	int64_t m_prevFrames = 0;
	uint64_t m_prevTime = 0;
	double m_fps = 0.0;
	/* setStyleSheet re-parses the QSS and re-polishes the widget every
	 * call, so only touch it when the colour actually changes */
	int m_dotState = -1;
	bool m_fontsApplied = false;

	void setDotState(int state)
	{
		if (m_dotState == state)
			return;
		m_dotState = state;
		m_dot->setStyleSheet(
			QString("QLabel{background:%1;border-radius:5px;"
				"min-width:10px;min-height:10px}")
				.arg(status_colors[state]));
	}

	QLabel *makeLabel(const QString &text, int ptDelta, bool bold,
			  const QString &color)
	{
		auto *l = new QLabel(text, this);
		QFont f = font();
		f.setPointSize(f.pointSize() + ptDelta);
		f.setBold(bold);
		l->setFont(f);
		if (!color.isEmpty())
			l->setStyleSheet(
				QString("QLabel{color:%1}").arg(color));
		l->setTextInteractionFlags(Qt::NoTextInteraction);
		return l;
	}

	void buildUI()
	{
		QString dim = palette()
				      .color(QPalette::PlaceholderText)
				      .name();
		QString acc = palette().color(QPalette::Highlight).name();

		auto *root = new QVBoxLayout(this);
		root->setContentsMargins(12, 10, 12, 10);
		root->setSpacing(8);

		/* Row 1 — status */
		auto *row1 = new QHBoxLayout();
		row1->setSpacing(8);

		m_dot = new QLabel(this);
		m_dot->setFixedSize(10, 10);
		m_dot->setStyleSheet(
			"QLabel{background:#888;border-radius:5px;"
			"min-width:10px;min-height:10px}");
		row1->addWidget(m_dot, 0, Qt::AlignVCenter);

		m_status = makeLabel(m_de ? "Inaktiv" : "Idle", 1, true, "");
		row1->addWidget(m_status, 0, Qt::AlignVCenter);
		row1->addStretch();
		root->addLayout(row1);

		/* Row 2 — stats grid */
		auto *grid = new QGridLayout();
		grid->setHorizontalSpacing(12);
		grid->setVerticalSpacing(2);
		for (int c = 0; c < 4; c++)
			grid->setColumnStretch(c, 1);

		QFont lblFont = font();
		lblFont.setPointSize(lblFont.pointSize() - 2);
		lblFont.setBold(true);

		QFont valFont("Consolas", font().pointSize() + 2);
		valFont.setBold(true);

		QString headers[4] = {"BITRATE", "FPS",
				      m_de ? "UPTIME" : "UPTIME",
				      m_de ? "DATEN" : "DATA"};

		for (int c = 0; c < 4; c++) {
			m_lbls[c] = new QLabel(headers[c], this);
			m_lbls[c]->setFont(lblFont);
			m_lbls[c]->setStyleSheet(
				QString("QLabel{color:%1}").arg(dim));
			m_lbls[c]->setTextInteractionFlags(
				Qt::NoTextInteraction);
			m_lbls[c]->setAlignment(Qt::AlignLeft |
						Qt::AlignBottom);
			grid->addWidget(m_lbls[c], 0, c);

			m_vals[c] = new QLabel("-", this);
			m_vals[c]->setFont(valFont);
			m_vals[c]->setStyleSheet(
				QString("QLabel{color:%1}").arg(acc));
			m_vals[c]->setTextInteractionFlags(
				Qt::NoTextInteraction);
			m_vals[c]->setAlignment(Qt::AlignLeft |
						Qt::AlignTop);
			grid->addWidget(m_vals[c], 1, c);
		}
		root->addLayout(grid);

		/* Separator */
		auto *sep = new QFrame(this);
		sep->setFrameShape(QFrame::HLine);
		sep->setFrameShadow(QFrame::Sunken);
		root->addWidget(sep);

		/* Info lines */
		m_videoLine = makeLabel("-", -1, false, "");
		m_audioLine = makeLabel("-", -1, false, "");
		m_serverLine = makeLabel("-", -1, false, dim);
		m_ipLine = makeLabel("-", -1, false, dim);

		/* Addresses are worth copying out of the dock */
		m_serverLine->setTextInteractionFlags(Qt::TextSelectableByMouse);
		m_ipLine->setTextInteractionFlags(Qt::TextSelectableByMouse);
		root->addWidget(m_videoLine);
		root->addWidget(m_audioLine);
		root->addWidget(m_serverLine);
		root->addWidget(m_ipLine);

		root->addStretch();
	}

	/* The OBS theme carries a blanket `QWidget { font-size; font-family }`
	 * rule, and a style sheet always beats setFont(), so the sizes chosen
	 * in buildUI() get thrown away. A style sheet set on the widget itself
	 * does outrank the application one, so re-assert the fonts that way --
	 * and only once the theme has been applied, since buildUI() runs
	 * before the widget is ever polished. */
	void applyFonts()
	{
		qreal base = font().pointSizeF();
		if (base <= 0.0)
			base = QApplication::font().pointSizeF();
		if (base <= 0.0)
			base = 9.0;

		QString dim = palette()
				      .color(QPalette::PlaceholderText)
				      .name();
		QString acc = palette().color(QPalette::Highlight).name();

		auto pt = [](qreal v) { return QString::number(v, 'f', 1); };

		m_status->setStyleSheet(
			QString("QLabel{font-size:%1pt;font-weight:bold}")
				.arg(pt(base + 1)));

		for (int c = 0; c < 4; c++) {
			m_lbls[c]->setStyleSheet(
				QString("QLabel{color:%1;font-size:%2pt;"
					"font-weight:bold}")
					.arg(dim, pt(base - 1.5)));
			m_vals[c]->setStyleSheet(
				QString("QLabel{color:%1;font-size:%2pt;"
					"font-weight:bold;font-family:"
					"'Consolas','Cascadia Mono',monospace}")
					.arg(acc, pt(base + 2)));
		}

		QString info = QString("QLabel{font-size:%1pt}")
				       .arg(pt(base - 0.5));
		QString infoDim = QString("QLabel{color:%1;font-size:%2pt}")
					  .arg(dim, pt(base - 0.5));
		m_videoLine->setStyleSheet(info);
		m_audioLine->setStyleSheet(info);
		m_serverLine->setStyleSheet(infoDim);
		m_ipLine->setStyleSheet(infoDim);
	}

	void refresh()
	{
		/* Held for the whole read: the source can otherwise be destroyed
		 * on libobs' destruction thread while we're looking at it */
		pthread_mutex_lock(&g_irl_sources_mutex);
		struct irl_source_data *d = nullptr;
		for (int i = 0; i < g_irl_source_count; i++) {
			if (g_irl_sources[i]) {
				d = g_irl_sources[i];
				break;
			}
		}

		if (d)
			refreshFrom(d);
		else
			setNoSource();
		pthread_mutex_unlock(&g_irl_sources_mutex);
	}

	void refreshFrom(struct irl_source_data *d)
	{

		long state = os_atomic_load_long(&d->connection_state);
		if (state < 0 || state > 3)
			state = 0;
		bool conn = (state == CONN_STATE_CONNECTED);

		static const char *de[] = {"Inaktiv", "Wartet\xe2\x80\xa6",
					   "Verbunden", "Getrennt"};
		static const char *en[] = {"Idle", "Listening\xe2\x80\xa6",
					   "Connected", "Disconnected"};

		setDotState((int)state);
		m_status->setText(m_de ? de[state] : en[state]);

		/* Bitrate */
		m_vals[0]->setText(
			conn ? fmt_bitrate(d->current_bitrate_kbps) : "-");

		/* FPS */
		uint64_t now = os_gettime_ns();
		int64_t frames = d->stats_total_frames;
		if (m_prevTime > 0 && now > m_prevTime) {
			double dt = (double)(now - m_prevTime) / 1e9;
			int64_t df = frames - m_prevFrames;
			if (dt > 0.05 && df >= 0)
				m_fps = df / dt;
		}
		m_prevFrames = frames;
		m_prevTime = now;
		m_vals[1]->setText(conn && m_fps > 0.1
					   ? QString::number(m_fps, 'f', 1)
					   : "-");

		/* Uptime */
		m_vals[2]->setText(
			conn ? fmt_uptime(d->stats_connect_time_ns) : "-");

		/* Data */
		uint64_t tb = d->stats_total_bytes;
		m_vals[3]->setText(tb > 0 ? fmt_bytes(tb) : "-");

		/* Video */
		if (d->stats_video_codec[0]) {
			QString v = QString("Video:  %1  %2\u00d7%3")
					    .arg(QString(d->stats_video_codec)
							 .toUpper())
					    .arg(d->stats_video_width)
					    .arg(d->stats_video_height);
			if (d->stats_video_pixfmt[0])
				v += QString("  %1").arg(d->stats_video_pixfmt);
			v += QString("  \u00b7  Frames: %L1").arg(frames);
			m_videoLine->setText(v);
		} else {
			m_videoLine->setText("-");
		}

		/* Audio */
		if (d->stats_audio_codec[0])
			m_audioLine->setText(
				QString("Audio:  %1  %2 Hz")
					.arg(QString(d->stats_audio_codec)
						     .toUpper())
					.arg(d->stats_audio_sample_rate));
		else
			m_audioLine->setText("-");

		/* Server */
		pthread_mutex_lock(&d->mutex);
		int proto = d->protocol;
		int port = d->port;
		bool srtla = d->srtla_enabled;
		int srtla_p = d->srtla_port;
		pthread_mutex_unlock(&d->mutex);

		QString s = QString("%1 \u00b7 Port %2")
				    .arg(proto == PROTOCOL_RTMP ? "RTMP"
							       : "SRT")
				    .arg(port);
		if (srtla)
			s += QString(" \u00b7 SRTLA \u2713 (:%1)")
				     .arg(srtla_p);
		m_serverLine->setText(s);

		QString ip_text;
		if (g_local_ip[0] && g_external_ip[0])
			ip_text = QString("LAN: %1  \u00b7  WAN: %2")
					  .arg(g_local_ip)
					  .arg(g_external_ip);
		else if (g_local_ip[0])
			ip_text = QString("LAN: %1").arg(g_local_ip);
		else
			ip_text = "-";
		m_ipLine->setText(ip_text);
	}

	void setNoSource()
	{
		setDotState(CONN_STATE_IDLE);
		m_status->setText(m_de ? "Keine Quelle" : "No source");
		for (int c = 0; c < 4; c++)
			m_vals[c]->setText("-");
		m_videoLine->setText("-");
		m_audioLine->setText("-");
		m_serverLine->setText("-");
		m_ipLine->setText("-");
		m_fps = 0;
		m_prevFrames = 0;
		m_prevTime = 0;
	}

protected:
	void showEvent(QShowEvent *e) override
	{
		QWidget::showEvent(e);
		if (!m_fontsApplied) {
			m_fontsApplied = true;
			applyFonts();
		}

		/* FPS restarts from this sample rather than averaging over
		 * the time the dock was hidden */
		m_prevTime = 0;
		refresh();
	}
};

/* ---- dock registration ---- */

/* Registering through the frontend rather than constructing our own
 * QDockWidget is what gets the monitor into View -> Docks and makes its
 * position and visibility survive an OBS restart. */
#define STATS_DOCK_ID "ezirl_monitor"

static bool g_dock_registered = false;

static QDockWidget *find_dock()
{
	QMainWindow *main = (QMainWindow *)obs_frontend_get_main_window();
	if (!main)
		return nullptr;
	return main->findChild<QDockWidget *>(QStringLiteral(STATS_DOCK_ID));
}

extern "C" void stats_dock_register(const char *locale)
{
	if (g_dock_registered)
		return;

	QMainWindow *main = (QMainWindow *)obs_frontend_get_main_window();
	if (!main)
		return;

	bool is_de = locale && (strncmp(locale, "de", 2) == 0);

	auto *widget = new StreamStatsWidget(is_de);
	widget->setMinimumSize(320, 190);

	/* OBS takes ownership of the widget and wraps it in its own dock */
	g_dock_registered = obs_frontend_add_dock_by_id(
		STATS_DOCK_ID, "EZIRL \u2014 Monitor", widget);

	if (!g_dock_registered)
		delete widget;
}

extern "C" void stats_dock_unregister(void)
{
	if (!g_dock_registered)
		return;
	obs_frontend_remove_dock(STATS_DOCK_ID);
	g_dock_registered = false;
}

extern "C" void stats_dialog_show(const char *locale)
{
	/* The dock is registered at load; the Tools entry just toggles it */
	stats_dock_register(locale);

	QDockWidget *dock = find_dock();
	if (!dock)
		return;

	dock->setVisible(!dock->isVisible());
	if (dock->isVisible()) {
		dock->raise();
		dock->activateWindow();
	}
}
