// wps2pdf-ppt —— WPP（演示）→ PDF / 另存
#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QFile>
#include <QString>
#include <QElapsedTimer>
#include <cstdio>
#include <unistd.h>
#include <wpp/wppapi.h>

using namespace wppapi;

static VARIANT argMissingV() {
    static VARIANT v;
    VariantInit(&v);
    V_VT(&v) = VT_ERROR;
    V_ERROR(&v) = 0x80020004;
    return v;
}

static bool isOoxmlEncrypted(const QString &path, const QString &ext) {
    if (ext != "pptx" && ext != "pptm") return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QByteArray h = f.read(4);
    return h.size() == 4 && (unsigned char)h[0] == 0xD0 &&
           (unsigned char)h[1] == 0xCF && (unsigned char)h[2] == 0x11 &&
           (unsigned char)h[3] == 0xE0;
}

static const char *errName(long hr) {
    switch ((unsigned)hr) {
        case 0: return "S_OK";
        case 0x80004005: return "E_FAIL";
        case 0x80070005: return "E_ACCESSDENIED（文件被占用/无权限）";
        case 0x80010105: return "RPC_E_SERVERFAULT（路径/目录问题或服务端拒绝）";
        case 0x80000008: return "E_OUTOFMEMORY / 启动失败";
        default: return "未知错误";
    }
}

static bool rebuildApp(IKRpcClient *&rpc, _Application *&app) {
    rpc = nullptr;
    app = nullptr;
    if (createWppRpcInstance(&rpc) != S_OK || !rpc) return false;
    rpc->setStartTimeout(30000000);
    if (rpc->getWppApplication((IUnknown **)&app) != S_OK || !app) return false;
    app->put_DisplayAlerts(ppAlertsNone);
    return true;
}

struct ConvOpts {
    int target = 0;
    int info = 0;
    QString ext = "pdf";
};

static int convertOne(_Application *app, const QString &src, const QString &dst,
                      const ConvOpts &opt) {
    Presentations *pres = nullptr;
    if (app->get_Presentations(&pres) != S_OK || !pres) return -1;
    BSTR s = SysAllocString((const OLECHAR *)src.utf16());
    _Presentation *p = nullptr;
    HRESULT hr = pres->Open(s, msoTrue, msoFalse, msoFalse,
                            (Presentation **)&p);
    if (hr != S_OK || !p) return (int)hr;

    if (!opt.info) {
        Slides *sl0 = nullptr;
        long cnt = 0;
        if (p->get_Slides(&sl0) == S_OK && sl0) sl0->get_Count(&cnt);
        printf("[开始] %s (%ld 张幻灯片)\n", src.toLocal8Bit().constData(), cnt);
        fflush(stdout);
    }

    if (opt.info) {
        BSTR nm = nullptr, pth = nullptr;
        p->get_Name(&nm);
        p->get_Path(&pth);
        Slides *sl = nullptr;
        long cnt = 0;
        if (p->get_Slides(&sl) == S_OK && sl) sl->get_Count(&cnt);
        printf("=== %s\n", src.toLocal8Bit().constData());
        printf("  名称: %s\n", nm ? QString::fromUtf16((const ushort *)nm).toLocal8Bit().constData() : "?");
        printf("  路径: %s\n", pth ? QString::fromUtf16((const ushort *)pth).toLocal8Bit().constData() : "?");
        printf("  幻灯片: %ld\n", cnt);
        p->Close();
        return 0;
    }

    BSTR out = SysAllocString((const OLECHAR *)dst.utf16());
    if (opt.target != 0) {
        hr = p->SaveAs(out, (PpSaveAsFileType)opt.target, msoTriStateMixed);
    } else {
        BSTR empty = SysAllocString((const OLECHAR *)u"");
        hr = p->ExportAsFixedFormat(out, ppFixedFormatTypePDF,
                                    ppFixedFormatIntentPrint, msoTriStateMixed,
                                    ppPrintHandoutVerticalFirst,
                                    ppPrintOutputSlides, msoFalse, nullptr,
                                    ppPrintAll, empty, 1, 1, 1, 1, 0,
                                    argMissingV());
    }
    p->Close();
    return (int)hr;
}

int main(int argc, char **argv) {
    QCoreApplication qapp(argc, argv);
    QString outdir;
    bool overwrite = false;
    int retry = 1;
    ConvOpts opt;
    QStringList files;
    for (int i = 1; i < argc; ++i) {
        QString a = QString::fromLocal8Bit(argv[i]);
        if (a == "-o" || a == "--outdir") {
            if (++i < argc) outdir = QString::fromLocal8Bit(argv[i]);
        } else if (a == "-y" || a == "--overwrite") {
            overwrite = true;
        } else if (a == "--retry") {
            if (++i < argc) retry = QString::fromLocal8Bit(argv[i]).toInt();
            if (retry < 1) retry = 1;
        } else if (a == "--info") {
            opt.info = 1;
        } else if (a == "--to") {
            if (++i >= argc) return 2;
            QString t = QString::fromLocal8Bit(argv[i]).toLower();
            opt.ext = t;
            if (t == "pptx") opt.target = ppSaveAsOpenXMLPresentation;
            else if (t == "ppt") opt.target = ppSaveAsPresentation;
            else opt.target = 0;
        } else {
            files << a;
        }
    }
    if (files.isEmpty()) return 2;

    IKRpcClient *rpc = nullptr;
    if (createWppRpcInstance(&rpc) != S_OK || !rpc) return 1;
    rpc->setStartTimeout(30000000); // 30s
    _Application *app = nullptr;
    if (rpc->getWppApplication((IUnknown **)&app) != S_OK || !app) {
        for (int i = 0; i < 3 && !app; ++i) {
            sleep(2);
            rebuildApp(rpc, app);
        }
    }
    if (!app) return 1;
    app->put_DisplayAlerts(ppAlertsNone);

    int failed = 0;
    for (const QString &src : files) {
        QFileInfo fi(src);
        if (!fi.exists()) { ++failed; continue; }
        if (isOoxmlEncrypted(fi.absoluteFilePath(), fi.suffix().toLower())) {
            fprintf(stderr, "FAIL %s 是加密演示文稿，暂不支持\n",
                    src.toLocal8Bit().constData());
            ++failed;
            continue;
        }
        QString dir = outdir.isEmpty() ? fi.absolutePath() : outdir;
        QDir().mkpath(dir);
        QString dst = QDir(dir).absoluteFilePath(fi.completeBaseName() + "." + opt.ext);
        if (QFileInfo::exists(dst) && !overwrite && !opt.info) {
            printf("SKIP %s\n", dst.toLocal8Bit().constData());
            continue;
        }
        if (opt.info) { convertOne(app, fi.absoluteFilePath(), dst, opt); continue; }
        QElapsedTimer timer;
        timer.start();
        int hr = -1;
        for (int attempt = 0; attempt < retry; ++attempt) {
            hr = convertOne(app, fi.absoluteFilePath(), dst, opt);
            if (hr == 0) break;
            if (hr != 0 && !rebuildApp(rpc, app)) break;
        }
        if (hr == 0) {
            printf("OK   %s -> %s  (%.1fs)\n", src.toLocal8Bit().constData(),
                   dst.toLocal8Bit().constData(), timer.elapsed() / 1000.0);
            fflush(stdout);
        } else {
            fprintf(stderr, "FAIL %s hr=0x%x (%s)\n", src.toLocal8Bit().constData(),
                    (unsigned)hr, errName(hr));
            ++failed;
        }
    }
    app->Quit();
    return failed ? 1 : 0;
}
