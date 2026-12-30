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
inline std::optional<rebuild::effects::Kind> catalogKind(const QString &name){
    using K=rebuild::effects::Kind;
    static const QMap<QString,K> types={
        {"Brilho e contraste",K::Brightness},
        {"Curvas de tom",K::Curves},
        {"Matiz, saturação e luminosidade",K::Hsl},
        {"Equilíbrio de cores",K::Balance},
        {"Extrair linhas",K::Extract},
        {"Detectar contorno manuscrito",K::Handwriting},
        {"Detectar bordas",K::Edges},
        {"Alterar cor do desenho",K::Recolor},
        {"Monocromático",K::Mono},
        {"Preto e branco",K::Dither},
        {"Inverter cores",K::InvertChannel},
        {"Mapa de degradê",K::GradientMap},
        {"Níveis",K::Levels},
        {"Substituir cor",K::Replace},
        {"Zoom",K::Zoom},
        {"Movimento",K::Motion},
        {"Rotação",K::Spin},
        {"Lente",K::Lens},
        {"Nitidez",K::LargeSharpen},
        {"Vidro fosco",K::Frost},
        {"Contorno duplo",K::DoubleOutline},
        {"Vitral",K::Stained},
        {"Borda molhada",K::Wet},
        {"Brilho interno",K::InnerGlow},
        {"Chanfro interno",K::InnerBevel},
        {"Chanfro externo",K::OuterBevel},
        {"Relevo",K::Relief},
        {"Alto-relevo",K::HighRelief},
        {"Alto-relevo HQ",K::ComicRelief},
        {"Gota",K::Drop},
        {"Contorno externo",K::Outline},
        {"Brilho externo",K::OuterGlow},
        {"Cetim",K::Satin},
        {"Sombra projetada",K::Shadow},
        {"Extrusão",K::Extrude},
        {"Raios de luz",K::Rays},
        {"Degradê linear",K::Linear},
        {"Degradê circular",K::Circle},
        {"Degradê radial",K::Radial},
        {"Linhas radiais",K::SpeedRadial},
        {"Linhas de velocidade",K::SpeedLines},
        {"Nuvens",K::Clouds},
        {"Código QR",K::QrCode},
        {"Aquarela",K::Watercolor},
        {"Remover fundo",K::Background},
        {"Fundo de animação",K::Anime},
        {"Fundo de quadrinho",K::Comic},
        {"Desvio cromático",K::Aberration},
        {"Glitch",K::Glitch},
        {"Ruído",K::Noise},
        {"Jogo retrô",K::Retro},
        {"Cromado",K::Chrome},
        {"Bloom",K::Bloom},
        {"Filtro de estrelas",K::Stars},
        {"Translúcido",K::Translucent},
        {"Cristais",K::Crystal},
        {"Hexagonal",K::Hex},
        {"Quadrada",K::Square},
        {"Triangular",K::Triangle},
        {"Pontilhismo",K::Dots},
        {"Pontos hexagonais",K::HexDots},
        {"Pontos quadrados",K::SquareDots},
        {"Expansão",K::Expand},
        {"Olho de peixe",K::Fish},
        {"Esférico",K::Sphere},
        {"Ondas",K::Waves},
        {"Ondulação",K::Ripple},
        {"Redemoinho",K::Swirl},
        {"Coordenadas polares",K::Polar},
        {"Tabela",K::Table},
        {"Moldura desfocada",K::Frame},
        {"Chuva",K::Rain},
    };
    auto it=types.constFind(name);
    if(it==types.cend())return std::nullopt;
    return it.value();
}
