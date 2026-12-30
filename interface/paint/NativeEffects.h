// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <rebuild/Document.h>
#include <rebuild/CatalogFilter.h>

// Keys match the controls in the pinned Paint catalog. Reject unsupported
// variants explicitly so a different effect is never silently applied.
inline std::optional<rebuild::FilterRequest> paintEffect(
    const QString &name, const QString &prefix, const QVariantMap &options)
{
    auto value = [&](const QString &key, int initial) {
        return options.value(prefix + key, initial).toInt();
    };
    rebuild::FilterRequest request;
    const double radius = value("radius", 8);
    if (name == "Gaussiano") {
        request.id = "gaussian blur";
        request.parameters = {{"horizRadius", radius}, {"vertRadius", radius}};
    } else if (name == "Mosaico") {
        request.id = "pixelize";
        request.parameters = {{"pixelWidth", radius}, {"pixelHeight", radius}};
    } else if (name == "Escala de cinza") {
        request.id = "desaturate";
        request.intensity = value("strength", 50);
    } else if (name == "Posterizar") {
        request.id = "posterize";
        request.parameters["steps"] = value("levels", 5);
    } else if (name == "Inverter cores" && !value("channel", 0)) {
        request.id = "invert";
    } else if (name == "Preto e branco" && !value("method", 0)) {
        request.id = "threshold";
        request.parameters["threshold"] = value("threshold", 128);
    } else if (name == "Nitidez" && radius <= 50) {
        request.id = "unsharp";
        request.parameters["halfSize"] = radius;
        request.intensity = value("strength", 50);
    } else {
        return std::nullopt;
    }
    return request;
}

// Additional catalog entries and the modes not represented by a native preset.
// Project IDs are permanent. They do not depend on the order of the menu,
// translations or the numeric values of the adapter's enum.
struct CatalogEntry {
    QString name;
    rebuild::effects::Kind kind;
    int adjustmentId;
};
inline const QVector<CatalogEntry> &catalogEntries(){
    using K=rebuild::effects::Kind;
    static const QVector<CatalogEntry> entries={
        {"Brilho e contraste",K::Brightness,8},
        {"Curvas de tom",K::Curves,9},
        {"Matiz, saturação e luminosidade",K::Hsl,10},
        {"Equilíbrio de cores",K::Balance,11},
        {"Extrair linhas",K::Extract,12},
        {"Detectar contorno manuscrito",K::Handwriting,13},
        {"Detectar bordas",K::Edges,14},
        {"Alterar cor do desenho",K::Recolor,15},
        {"Monocromático",K::Mono,16},
        {"Preto e branco",K::Dither,3},
        {"Inverter cores",K::InvertChannel,1},
        {"Mapa de degradê",K::GradientMap,17},
        {"Níveis",K::Levels,18},
        {"Substituir cor",K::Replace,19},
        {"Zoom",K::Zoom,20},
        {"Movimento",K::Motion,21},
        {"Rotação",K::Spin,22},
        {"Lente",K::Lens,23},
        {"Nitidez",K::LargeSharpen,7},
        {"Vidro fosco",K::Frost,24},
        {"Contorno duplo",K::DoubleOutline,25},
        {"Vitral",K::Stained,26},
        {"Borda molhada",K::Wet,27},
        {"Brilho interno",K::InnerGlow,28},
        {"Chanfro interno",K::InnerBevel,29},
        {"Chanfro externo",K::OuterBevel,30},
        {"Relevo",K::Relief,31},
        {"Alto-relevo",K::HighRelief,32},
        {"Alto-relevo HQ",K::ComicRelief,33},
        {"Gota",K::Drop,34},
        {"Contorno externo",K::Outline,35},
        {"Brilho externo",K::OuterGlow,36},
        {"Cetim",K::Satin,37},
        {"Sombra projetada",K::Shadow,38},
        {"Extrusão",K::Extrude,39},
        {"Raios de luz",K::Rays,40},
        {"Degradê linear",K::Linear,41},
        {"Degradê circular",K::Circle,42},
        {"Degradê radial",K::Radial,43},
        {"Linhas radiais",K::SpeedRadial,44},
        {"Linhas de velocidade",K::SpeedLines,45},
        {"Nuvens",K::Clouds,46},
        {"Código QR",K::QrCode,47},
        {"Aquarela",K::Watercolor,48},
        {"Remover fundo",K::Background,49},
        {"Fundo de animação",K::Anime,50},
        {"Fundo de quadrinho",K::Comic,51},
        {"Desvio cromático",K::Aberration,52},
        {"Glitch",K::Glitch,53},
        {"Ruído",K::Noise,54},
        {"Jogo retrô",K::Retro,55},
        {"Cromado",K::Chrome,56},
        {"Bloom",K::Bloom,57},
        {"Filtro de estrelas",K::Stars,58},
        {"Translúcido",K::Translucent,59},
        {"Cristais",K::Crystal,60},
        {"Hexagonal",K::Hex,61},
        {"Quadrada",K::Square,62},
        {"Triangular",K::Triangle,63},
        {"Pontilhismo",K::Dots,64},
        {"Pontos hexagonais",K::HexDots,65},
        {"Pontos quadrados",K::SquareDots,66},
        {"Expansão",K::Expand,67},
        {"Olho de peixe",K::Fish,68},
        {"Esférico",K::Sphere,69},
        {"Ondas",K::Waves,70},
        {"Ondulação",K::Ripple,71},
        {"Redemoinho",K::Swirl,72},
        {"Coordenadas polares",K::Polar,73},
        {"Tabela",K::Table,74},
        {"Moldura desfocada",K::Frame,75},
        {"Chuva",K::Rain,76},
    };
    return entries;
}
inline std::optional<rebuild::effects::Kind> catalogKind(const QString &name){
    for(const auto &item:catalogEntries())if(item.name==name)return item.kind;
    return std::nullopt;
}
