#include "FlowReader.h"

#include "../Names.h"
#include "updraft/base/Text.h"

namespace updraft::uds
{

void FlowReader::read(const Line& l, const Words& toks, bool inBlock)
{
    const auto kw = ConditionReader::braced(toks[0].text);

    if (!kw)
    {
        err(l, toks[0], T::fmt("malformed ${...} keyword '%1'", { toks[0].text }));
        return;
    }

    if (!inBlock)
    {
        err(l, toks[0], T::fmt("${%1} outside Section/Function", { *kw }));
        return;
    }

    const std::string lower = base::Text::lower(*kw);
    if (lower == "if")
    {
        beginIf(l, toks);
    }
    else if (lower == "elseif")
    {
        elseIf(l, toks);
    }
    else if (lower == "else")
    {
        elseBranch(l);
    }
    else if (lower == "endif")
    {
        endBlock(l, Frame::If);
    }
    else if (lower == "while")
    {
        beginWhile(l, toks);
    }
    else if (lower == "endwhile")
    {
        endBlock(l, Frame::While);
    }
    else if (lower == "foreach")
    {
        beginForEach(l, toks);
    }
    else if (lower == "endforeach")
    {
        endBlock(l, Frame::ForEach);
    }
    else
    {
        err(l, toks[0], T::fmt("undefined constant ${%1}", { *kw }));
    }
}

void FlowReader::close(const Line& at)
{
    if (m_frames.empty())
    {
        return;
    }

    const Frame& frame = m_frames.back();

    diag(at, 1,
         T::fmt("unclosed ${%1} (opened at line %2)",
         {
             frame.kind == Frame::If      ? "If"
             : frame.kind == Frame::While ? "While"
                                          : "ForEach",
             T::num(frame.line)
         }));
    m_frames.clear();
}

void FlowReader::decide(Frame& f, const std::optional<Cond>& cond, const Line& l)
{
    if (!f.parentLive || !cond)
    {
        f.live = false;
        return;
    }

    if (cond->constant)
    {
        f.live = *cond->constant && !f.chainTaken;

        if (f.live)
        {
            f.chainTaken = true;
        }

        return;
    }

    if (f.chainTaken)
    {
        f.live = false;
        return;
    }

    f.live = true;
    f.jf =
        m_block.add(CodeBlock::jumpIfFalse(cond->json), l); // emitted directly: the frame may not be on the stack yet
}

bool FlowReader::nestingOk(const Line& l)
{
    if (m_frames.size() < kMaxNesting)
    {
        return true;
    }

    err(l, T::fmt("blocks nested deeper than %1", { T::num(kMaxNesting) }));
    return false;
}

void FlowReader::beginIf(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    const auto cond = m_conditions.read(l, toks, 1);
    Frame frame;
    frame.kind = Frame::If;
    frame.parentLive = live();
    frame.line = l.line;

    decide(frame, cond, l);
    m_frames.push_back(frame);
}

void FlowReader::elseIf(const Line& l, const Words& toks)
{
    if (m_frames.empty() || m_frames.back().kind != Frame::If || m_frames.back().seenElse)
    {
        err(l, "${ElseIf} without ${If}");
        return;
    }

    const auto cond = m_conditions.read(l, toks, 1);
    Frame& frame = m_frames.back();

    closeBranch(frame);
    frame.live = false;
    decide(frame, cond, l);
}

void FlowReader::elseBranch(const Line& l)
{
    if (m_frames.empty() || m_frames.back().kind != Frame::If || m_frames.back().seenElse)
    {
        err(l, "${Else} without ${If}");
        return;
    }

    Frame& frame = m_frames.back();

    closeBranch(frame);
    frame.seenElse = true;
    frame.live = frame.parentLive && !frame.chainTaken;
}

void FlowReader::closeBranch(Frame& f)
{
    if (f.parentLive && f.live && !f.chainTaken)
    {
        m_block.add(CodeBlock::instr("__jmp"));
        f.endJumps.push_back(m_block.next() - 1);
    }

    if (f.jf >= 0)
    {
        m_block.patch(f.jf, m_block.next());
        f.jf = -1;
    }
}

void FlowReader::endBlock(const Line& l, Frame::Kind kind)
{
    if (m_frames.empty() || m_frames.back().kind != kind)
    {
        err(l, "unexpected block terminator (no matching opener)");
        return;
    }

    const Frame frame = m_frames.back();

    m_frames.pop_back();

    if (kind == Frame::If)
    {
        if (frame.jf >= 0)
        {
            m_block.patch(frame.jf, m_block.next());
        }

        for (int j : frame.endJumps)
        {
            m_block.patch(j, m_block.next());
        }

        return;
    }

    if (!frame.parentLive || !frame.live)
    {
        return;
    }

    if (kind == Frame::ForEach)
    {
        Instr inc = CodeBlock::instr("IntOp");
        inc.args = { frame.var, "$" + frame.var, "+", "1" };

        m_block.add(inc, l);
    }

    m_block.add(CodeBlock::instr("__jmp", frame.loopTop), l);

    if (frame.jf >= 0)
    {
        m_block.patch(frame.jf, m_block.next());
    }
}

void FlowReader::beginWhile(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    const auto cond = m_conditions.read(l, toks, 1);
    Frame frame;
    frame.kind = Frame::While;
    frame.parentLive = live();
    frame.line = l.line;
    frame.loopTop = m_block.next();

    decide(frame, cond, l);
    m_frames.push_back(frame);
}

void FlowReader::beginForEach(const Line& l, const Words& toks)
{
    if (!nestingOk(l))
    {
        return;
    }

    Frame frame;
    frame.kind = Frame::ForEach;
    frame.parentLive = live();
    frame.line = l.line;
    bool ok = toks.size() == 4;

    if (!ok)
    {
        err(l, "${ForEach} expects: ${ForEach} $var from to");
    }
    else
    {
        const std::string upper = toks[1].text.starts_with('$') ? T::upper(toks[1].text.substr(1)) : std::string();
        if (!toks[1].text.starts_with('$') || !varKnown(upper) || Names::readOnly(upper))
        {
            err(l, toks[1], "first argument must be a writable variable");
            ok = false;
        }

        ok = checkString(l, toks[2], toks[2].text) && ok;
        ok = checkString(l, toks[3], toks[3].text) && ok;
    }

    if (!ok || !frame.parentLive)
    {
        frame.live = false;
        m_frames.push_back(frame);
        return;
    }

    frame.var = T::upper(toks[1].text.substr(1));

    Instr init = CodeBlock::instr("StrCpy");
    init.args = { frame.var, toks[2].text };

    m_block.add(init, l);
    frame.loopTop = m_block.next();
    frame.jf = m_block.add(CodeBlock::jumpIfFalse(ConditionReader::object(
                               { { "k", "cmp" }, { "op", "<=" }, { "a", "$" + frame.var }, { "b", toks[3].text } })),
                           l);
    frame.live = true;
    m_frames.push_back(frame);
}

} // namespace updraft::uds
