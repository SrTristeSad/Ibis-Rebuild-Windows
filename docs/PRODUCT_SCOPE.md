# Escopo do Ibis-Rebuild-Windows

## Objetivo obrigatório

Construir um programa de ilustração gratuito para Windows, em C++, usando
o Krita como núcleo original e uma interface independente que ofereça a
experiência de trabalho familiar do ibisPaint.

**O projeto não é um editor genérico nem uma personalização da interface
do Krita.** A paridade buscada é de funcionalidades, fluxo de uso,
organização dos controles e facilidade de acesso. A composição visual deve
priorizar a tela de desenho e controles compactos e contextuais. A
apresentação provisória deve ser visualmente distinta da proprietária,
sem exigir que a identidade artística definitiva seja desenvolvida agora.

## Ordem de desenvolvimento

1. **Paridade de experiência:** recuperar todas as funções, hierarquia de
   controles, organização das ferramentas e interações de desenho familiares.
   Usar uma apresentação visual provisória, evitando trabalho prematuro de
   marca, estilo artístico e personalização estética.
2. **Validação:** comparar os fluxos e testar as ferramentas na interface
   real, corrigindo diferenças que dificultem a utilização.
3. **Identidade visual definitiva:** somente depois da aprovação pelo
   criador, aplicar a identidade artística escolhida por ele. Preservar os
   fluxos já validados durante essa personalização.

A familiaridade deve vir de como as ferramentas são encontradas e utilizadas,
não de uma reprodução exata ou visualmente indistinguível da interface
proprietária de referência.

A referência de comportamento pode orientar o projeto sem obrigar que os
algoritmos, efeitos ou formatos de arquivo sejam idênticos. Não se deve
substituir uma interação essencial por um formulário técnico só porque
o núcleo já possui uma API equivalente.

## Arquitetura inegociável

- Núcleo Krita: preservar exatamente a revisão fixada em UPSTREAM.lock.
- Camada de simplificação: C++, independente da apresentação, traduzindo
  as operações de desenho para as bibliotecas nativas.
- Interface: C++/Qt, independente da interface original do Krita.
- Não substituir o núcleo por um motor paralelo de desenho nem adicionar
  Lua, WebView ou uma interface web.
- Preservar funcionalidades recuperadas, documentos e compatibilidade.

## Critérios de aceitação por fluxo

| Área | Experiência exigida |
| --- | --- |
| Área de desenho | Tela em destaque; controles compactos, contextualizados, zoom, deslocamento e modo de desenho com mínimo de interrupções. |
| Ferramentas | Acesso direto às ferramentas principais; cada modo deve realizar uma ação real e exibir seus próprios controles. Não contar APIs, botões inativos ou versões meramente demonstrativas como paridade. |
| Pincéis | Seleção por visualização, favoritos, tamanho, opacidade, pressão, estabilização; borracha, mistura e desfoque acessíveis sem navegar por formulários técnicos. |
| Cores e preenchimento | Seletor intuitivo, histórico, favoritos, conta-gotas e preenchimento com controles de tolerância e referência. |
| Camadas | Miniaturas, tipos identificáveis, criação/seleção, ordem, visibilidade, opacidade, mesclagem, recorte e proteção alfa; propriedades no contexto da camada. |
| Texto | Criar ou selecionar uma camada vetorial; inserir vários objetos de texto nela; selecionar, editar, mover, girar, redimensionar e excluir cada objeto sem alterar os demais. Fonte, tamanho, cor, contorno e alinhamento contextualizados, prévia durante a edição. |
| Seleções e transformação | Retângulo, elipse, laço, varinha mágica e demais modos planejados; transformação diretamente na tela com prévia, confirmação e cancelamento. |
| Réguas e desenho assistido | Formas, réguas, simetria, perspectiva e estabilização acessíveis durante o desenho. |
| Filtros e efeitos | Catálogo organizado por finalidade, controles de intensidade, prévia e confirmação/cancelamento. |
| Projetos | Abrir, salvar e recuperar preservando camadas e textos editáveis; importar/exportar formatos suportados com avisos explicando perdas. |
| Histórico | Desfazer/refazer restauram o documento e os objetos editáveis, não somente os pixels. |

Esse quadro é o requisito mínimo de experiência, não uma afirmação de que
todas essas áreas já estejam prontas. Os fluxos devem ser comparados com a
referência de uso ao longo do desenvolvimento para identificar funções
ausentes, etapas desnecessárias ou controles difíceis de encontrar.

## Definição de concluído

Para marcar uma ferramenta ou fluxo como concluído:

1. Implementar o comportamento pela camada de simplificação e pelo motor
   nativo, preservando o núcleo.
2. Tornar o recurso acessível na interface real, com controles contextuais
   e fluxo simples; não apenas pelo teste do adaptador.
3. Validar operações, cancelamento, histórico e persistência quando
   aplicáveis.
4. Executar teste de interação da interface, incluindo ações na tela e
   estados resultantes; conferir capturas e proporções em resoluções
   diferentes quando a apresentação for modificada.
5. Registrar limitações remanescentes e validar a compilação no Windows.
6. Para uma versão destinada ao usuário, gerar e testar o pacote para
   Windows e indicar o commit que contém a implementação.

Testes verdes de compilação e do motor não demonstram paridade de
experiência. Não declarar a interface completa sem comparar os fluxos
previstos, confirmar a ergonomia em uso real e explicitar as diferenças.
Não atribuir percentuais de paridade sem uma matriz verificável de
requisitos testados.
