#include <QDialog>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QApplication>
#include <QClipboard>
#include <QPalette>

#include <obs-module.h>
#include <obs-frontend-api.h>

#include "help-dialog.hpp"

static QDialog *g_help_dlg = nullptr;
static QTextBrowser *g_browser = nullptr;

/* Text lives in data/locale/<lang>.ini under Help.* */
static QString tr(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

static QString build_html(const char *local_ip, const char *external_ip,
			  const char *version)
{
	QString lip = local_ip && local_ip[0] ? local_ip : "?.?.?.?";
	QString eip = external_ip && external_ip[0]
			      ? external_ip
			      : "...";

	QWidget *w = QApplication::activeWindow();
	QPalette pal = w ? w->palette() : QApplication::palette();

	QString bg = pal.color(QPalette::Base).name();
	QString fg = pal.color(QPalette::Text).name();
	QString bg2 = pal.color(QPalette::AlternateBase).name();
	QString accent = pal.color(QPalette::Highlight).name();
	QString dimmed = pal.color(QPalette::PlaceholderText).name();
	QString link = pal.color(QPalette::Link).name();

	return QString(
		"<!DOCTYPE html>"
		"<html><head><meta charset='utf-8'><style>"
		"body { font-family: sans-serif; font-size: 13px; "
		"  background: %1; color: %2; padding: 16px 20px; line-height: 1.55; }"
		"h1 { font-size: 18px; font-weight: 600; margin: 0 0 2px 0; }"
		".ver { color: %3; font-size: 11px; margin-bottom: 18px; }"
		"h2 { font-size: 13px; font-weight: 700; text-transform: uppercase; "
		"  letter-spacing: 1px; color: %3; border-bottom: 1px solid %4; "
		"  padding-bottom: 4px; margin: 22px 0 10px 0; }"
		".ip-row { background: %4; border-radius: 4px; padding: 8px 12px; "
		"  margin-bottom: 6px; }"
		".ip-label { font-size: 11px; color: %3; }"
		".ip-val { font-family: monospace; font-size: 15px; font-weight: 700; "
		"  color: %5; }"
		"ol { padding-left: 22px; margin: 6px 0; }"
		"li { margin-bottom: 6px; }"
		"code { background: %4; padding: 1px 5px; border-radius: 3px; font-size: 12px; }"
		".note { background: %4; border-left: 3px solid %5; "
		"  padding: 8px 12px; border-radius: 0 4px 4px 0; margin: 10px 0; font-size: 12px; }"
		".q { font-weight: 700; color: %5; margin-top: 12px; }"
		".a { margin-bottom: 8px; padding-left: 12px; font-size: 12px; color: %2; }"
		"a { color: %6; }"
		"</style></head><body>")
		       .arg(bg, fg, dimmed, bg2, accent, link)

	       + QString("<h1>%1</h1><div class='ver'>Version %2</div>").arg(tr("Help.Title")).arg(version)

	       + QString("<h2>%1</h2>").arg(tr("Help.YourNetwork"))
	       + QString("<div class='ip-row'><div class='ip-label'>%1</div>"
			 "<div class='ip-val'>%2</div></div>")
			 .arg(tr("Help.LocalIpLabel"))
			 .arg(lip)
	       + QString("<div class='ip-row'><div class='ip-label'>%1</div>"
			 "<div class='ip-val'>%2</div></div>")
			 .arg(tr("Help.ExternalIpLabel"))
			 .arg(eip)

	       + QString("<h2>%1</h2><p>%2</p>").arg(tr("Help.PortFwd")).arg(tr("Help.PortFwdIntro"))
	       + QString("<ol>"
			 "<li>%1</li>"
			 "<li>%2</li>"
			 "<li>%3</li>"
			 "<li>%4</li>"
			 "</ol>")
			 .arg(tr("Help.Step1"))
			 .arg(QString(tr("Help.Step2")).arg(lip))
			 .arg(tr("Help.Step3"))
			 .arg(QString(tr("Help.Step4")).arg(eip))
	       + QString("<div class='note'>%1</div>").arg(QString(tr("Help.SameWifiNote")).arg(lip))

	       + QString("<h2>%1</h2><p>%2</p>").arg(tr("Help.DuckdnsTitle")).arg(tr("Help.DuckdnsIntro"))
	       + QString("<ol><li>%1</li><li>%2</li><li>%3</li><li>%4</li><li>%5</li></ol>")
			 .arg(tr("Help.DuckStep1"))
			 .arg(tr("Help.DuckStep2"))
			 .arg(tr("Help.DuckStep3"))
			 .arg(tr("Help.DuckStep4"))
			 .arg(tr("Help.DuckStep5"))
	       + QString("<p>%1<br><code>%2</code></p>").arg(tr("Help.DuckExample")).arg(tr("Help.DuckExampleUrl"))

	       + QString("<h2>%1</h2><p>%2</p>").arg(tr("Help.SrtlaTitle")).arg(tr("Help.SrtlaIntro"))
	       + QString("<ol><li>%1</li><li>%2</li><li>%3</li><li>%4</li></ol>")
			 .arg(tr("Help.SrtlaStep1"))
			 .arg(tr("Help.SrtlaStep2"))
			 .arg(tr("Help.SrtlaStep3"))
			 .arg(tr("Help.SrtlaStep4"))

	       + QString("<h2>%1</h2>").arg(tr("Help.FaqTitle"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ1")).arg(tr("Help.FaqA1"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ2")).arg(tr("Help.FaqA2"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ3")).arg(tr("Help.FaqA3"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ4")).arg(tr("Help.FaqA4"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ5")).arg(tr("Help.FaqA5"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ6")).arg(tr("Help.FaqA6"))
	       + QString("<div class='q'>%1</div><div class='a'>%2</div>").arg(tr("Help.FaqQ7")).arg(tr("Help.FaqA7"))

	       + "</body></html>";
}

extern "C" void irl_clipboard_set_text(const char *text)
{
	if (!text || !text[0])
		return;

	QClipboard *clip = QApplication::clipboard();
	if (clip)
		clip->setText(QString::fromUtf8(text));
}

extern "C" void help_dialog_show(const char *local_ip,
				 const char *external_ip,
				 const char *version)
{
	if (g_help_dlg) {
		g_browser->setHtml(build_html(local_ip, external_ip, version));
		g_help_dlg->show();
		g_help_dlg->raise();
		g_help_dlg->activateWindow();
		return;
	}

	QWidget *parent = (QWidget *)obs_frontend_get_main_window();

	g_help_dlg = new QDialog(parent);
	g_help_dlg->setWindowTitle(tr("Help.WindowTitle"));
	g_help_dlg->resize(580, 700);
	g_help_dlg->setAttribute(Qt::WA_DeleteOnClose);
	QObject::connect(g_help_dlg, &QDialog::destroyed, []() {
		g_help_dlg = nullptr;
		g_browser = nullptr;
	});

	g_browser = new QTextBrowser(g_help_dlg);
	g_browser->setOpenExternalLinks(true);
	g_browser->setHtml(build_html(local_ip, external_ip, version));

	QVBoxLayout *layout = new QVBoxLayout(g_help_dlg);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(g_browser);

	g_help_dlg->show();
}
