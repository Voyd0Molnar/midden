# FreeBSD port of MIDDEN. Copy this folder to /usr/ports/editors/midden, then
#   make makesum && make install clean
# (makesum writes distinfo once a release tag exists on GitHub).

PORTNAME=	midden
DISTVERSION=	0.3.2
CATEGORIES=	editors

MAINTAINER=	ports@FreeBSD.org
COMMENT=	Writing environment for the humanities
WWW=		https://github.com/Voyd0Molnar/midden

LICENSE=	MPL20 MIT
LICENSE_COMB=	multi
LICENSE_FILE_MPL20=	${WRKSRC}/LICENSE
LICENSE_FILE_MIT=	${WRKSRC}/third_party/microtex/LICENSE

LIB_DEPENDS=	libgit2.so:devel/libgit2 \
		libhunspell-1.7.so:textproc/hunspell \
		libmd4c.so:textproc/md4c \
		libstemmer.so:textproc/snowball \
		libtinyxml2.so:textproc/tinyxml2

USES=		cmake compiler:c++20-lang kde:6 pkgconfig qt:6
USE_GITHUB=	yes
GH_ACCOUNT=	Voyd0Molnar
GH_TUPLE=	NanoMichael:MicroTeX:0e3707f6dafebb121d98b53c64364d16fefe481d:microtex/third_party/microtex
USE_KDE=	syntaxhighlighting
USE_QT=		base multimedia pdf sqldriver-sqlite:run svg tools:build

CMAKE_OFF=	MIDDEN_BUILD_TESTS

OPTIONS_DEFINE=		EXPORT OCR OFFICE
OPTIONS_DEFAULT=	EXPORT OCR
EXPORT_DESC=		DOCX/ODT export with pandoc
OCR_DESC=		Text from scanned PDFs with tesseract
OFFICE_DESC=		ODT, DOCX and plain-text sources with LibreOffice
EXPORT_RUN_DEPENDS=	pandoc:textproc/hs-pandoc
OCR_RUN_DEPENDS=	tesseract:graphics/tesseract
OFFICE_RUN_DEPENDS=	soffice:editors/libreoffice

.include <bsd.port.mk>
